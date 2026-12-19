#include "can_simulator_node.h"

#if defined(ROLE_CAN_SIMULATOR)

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <esp_wifi.h>
#include "log.h"
#include "espnow_security_helper.h"

static const char *TAG = "CanSim";

CanSimulatorNode::CanSimulatorNode()
    : _initialized(false),
      _profile(SimStreamProfile::HONDA_UDS),
      _standalonePreset(SimPreset::IDLE),
      _txEnabled(true),
      _ecoMode(true),
      _webUiConnected(false),
      _rawLog(false),
      _isoTpBurstActive(false),
      _isoTpBuf{0},
      _isoTpOffset(0),
      _isoTpSeqNum(1),
      _lastIsoTpStepMs(0),
      _seq(0),
      _totalFrames(0),
      _framesThisSec(0),
      _lastFps(0),
      _lastHeartbeatMs(0),
      _lastDid0110Ms(0),
      _lastAuxMs(0),
      _lastObdFrameMs(0),
      _lastStatMs(0),
      _lastTxActivityMs(0),
      _lastParamChangeMs(0),
      _auxStep(0),
      _obdStep(0),
      _lastButtonPollMs(0),
      _btnLastRaw(HIGH),
      _btnPressed(false),
      _btnLongHandled(false),
      _btnPressStartMs(0),
      _serialBuf{0},
      _serialLen(0) {
}

CanSimulatorNode::~CanSimulatorNode() {
    end();
}

bool CanSimulatorNode::begin() {
    end();

    pinMode(PIN_LED_STATUS, OUTPUT);
    digitalWrite(PIN_LED_STATUS, HIGH); // Active LOW -> tắt ban đầu
    pinMode(PIN_BUTTON_BOOT, INPUT_PULLUP);

    // Khởi tạo ở mức công suất phát thấp (2 dBm) để giảm nhiệt tối đa trên bàn test
    if (!EspNowSecurityHelper::beginSecuredNode(_espNow, CanNodeRole::CAN_SIMULATOR, ESPNOW_CAN_CHANNEL, WIFI_POWER_2dBm)) {
        LOG_E(TAG, "Khoi tao ESP-NOW Channel %u that bai!", static_cast<unsigned>(ESPNOW_CAN_CHANNEL));
        return false;
    }

    if (getCpuFrequencyMhz() != 80) {
        setCpuFrequencyMhz(80);
    }

    // Bật modem power-save ở chế độ Eco để hạ nhiệt RF
    esp_wifi_set_ps(_ecoMode ? WIFI_PS_MIN_MODEM : WIFI_PS_NONE);

    _espNow.onPacket([this](const CanPacket &packet) {
        handleIncomingPacket(packet);
    });

    _ecu.resetToKeyOn();

    uint32_t now = millis();
    _lastHeartbeatMs = now;
    _lastDid0110Ms = now;
    _lastAuxMs = now;
    _lastObdFrameMs = now;
    _lastStatMs = now;
    _lastParamChangeMs = 0;
    _initialized = true;

    LOG_I(TAG, "ESP-NOW Simulator san sang: Ch=%u | Profile=%s | ECO=%s | TXPwr=%.1fdBm | CPU=%luMHz",
          static_cast<unsigned>(_espNow.getChannel()),
          profileToString(_profile),
          _ecoMode ? "ON" : "OFF",
          static_cast<int8_t>(_espNow.getTxPower()) * 0.25f,
          static_cast<unsigned long>(getCpuFrequencyMhz()));
    LOG_I(TAG, "Go 'help' de xem lenh Serial hoac ket noi Web UI (tools/can_simulator_ui/index.html).");

    return true;
}

void CanSimulatorNode::end() {
    if (_initialized) {
        _espNow.end();
        digitalWrite(PIN_LED_STATUS, HIGH);
        _initialized = false;
    }
}

uint32_t CanSimulatorNode::getRecommendedLoopDelayMs() const {
    if (_isoTpBurstActive) {
        return _ecoMode ? kIsoTpStepEcoMs : kIsoTpStepTurboMs;
    }
    if (_ecoMode) {
        return _ecu.isEngineRunning() ? 10U : 15U;
    }
    return 2U;
}

void CanSimulatorNode::setEcoMode(bool enabled) {
    _ecoMode = enabled;
    if (_initialized) {
        esp_wifi_set_ps(_ecoMode ? WIFI_PS_MIN_MODEM : WIFI_PS_NONE);
        _espNow.setTxPower(_ecoMode ? WIFI_POWER_2dBm : WIFI_POWER_8_5dBm);
    }
}

bool CanSimulatorNode::applyTxPowerDbm(uint32_t dbm) {
    wifi_power_t pwr = WIFI_POWER_2dBm;
    if (dbm <= 2)       pwr = WIFI_POWER_2dBm;
    else if (dbm <= 5)  pwr = WIFI_POWER_5dBm;
    else if (dbm <= 8)  pwr = WIFI_POWER_8_5dBm;
    else                pwr = WIFI_POWER_11dBm;
    return _espNow.setTxPower(pwr);
}

void CanSimulatorNode::markActivity() {
    _lastParamChangeMs = millis();
}

void CanSimulatorNode::update() {
    if (!_initialized) {
        return;
    }

    uint32_t now = millis();

    _espNow.update();
    handleSerialInput();
    handleButton(now);

    if (_txEnabled) {
        uint32_t hbInterval = _ecoMode ? kHeartbeatEcoMs : kHeartbeatTurboMs;
        if (now - _lastHeartbeatMs >= hbInterval) {
            _lastHeartbeatMs = now;
            _espNow.sendHeartbeat(CanBusState::RUNNING, CanBitrate::KBPS_500, CanMode::NORMAL, _totalFrames);
        }
        processStream(now);
    }

    updateLed(now);
    pushStatLine(now);
}

void CanSimulatorNode::handleSerialInput() {
    while (Serial.available() > 0) {
        int ch = Serial.read();
        if (ch < 0) {
            break;
        }

        if (ch == '\r' || ch == '\n') {
            if (_serialLen > 0) {
                _serialBuf[_serialLen] = '\0';
                executeCommand(_serialBuf);
                _serialLen = 0;
            }
        } else if (ch == '\b' || ch == 0x7F) {
            if (_serialLen > 0) {
                _serialLen--;
            }
        } else if (ch >= 0x20 && ch <= 0x7E) {
            if (_serialLen < sizeof(_serialBuf) - 1) {
                _serialBuf[_serialLen++] = static_cast<char>(ch);
            }
        }
    }
}

void CanSimulatorNode::executeCommand(const char *cmd) {
    if (cmd == nullptr || cmd[0] == '\0') {
        return;
    }

    if (strcmp(cmd, "#CONNECT") == 0) {
        _webUiConnected = true;
        Serial.printf("#OK SIMULATOR READY CH=%u PROFILE=%s TX=%s ECO=%d TXPWR=%.1f\n",
                      static_cast<unsigned>(_espNow.getChannel()),
                      profileToString(_profile),
                      _txEnabled ? "ON" : "OFF",
                      _ecoMode ? 1 : 0,
                      static_cast<int8_t>(_espNow.getTxPower()) * 0.25f);
        return;
    }

    if (strcmp(cmd, "#DISCONNECT") == 0) {
        _webUiConnected = false;
        Serial.println("#OK DISCONNECTED");
        return;
    }

    if (strcmp(cmd, "#PING") == 0) {
        _espNow.sendHeartbeat(CanBusState::RUNNING, CanBitrate::KBPS_500, CanMode::NORMAL, _totalFrames);
        Serial.printf("#OK PONG CH=%u NOW_TX=%lu TEMP=%.1f\n",
                      static_cast<unsigned>(_espNow.getChannel()),
                      static_cast<unsigned long>(_espNow.getPacketsSent()),
                      temperatureRead());
        return;
    }

    if (strncmp(cmd, "#SET STREAM ", 12) == 0) {
        const char *mode = cmd + 12;
        if (strcmp(mode, "HONDA_UDS") == 0) {
            _profile = SimStreamProfile::HONDA_UDS;
        } else if (strcmp(mode, "OBD2_29BIT") == 0) {
            _profile = SimStreamProfile::OBD2_29BIT;
        } else if (strcmp(mode, "OBD2_11BIT") == 0) {
            _profile = SimStreamProfile::OBD2_11BIT;
        } else {
            Serial.println("#ERR UNKNOWN STREAM");
            return;
        }
        _isoTpBurstActive = false;
        markActivity();
        Serial.printf("#OK STREAM=%s\n", profileToString(_profile));
        return;
    }

    if (strncmp(cmd, "#SET TX ", 8) == 0) {
        const char *flag = cmd + 8;
        _txEnabled = (strcmp(flag, "1") == 0 || strcmp(flag, "ON") == 0 || strcmp(flag, "on") == 0);
        if (!_txEnabled) {
            _isoTpBurstActive = false;
        } else {
            markActivity();
        }
        Serial.printf("#OK TX=%s\n", _txEnabled ? "ON" : "OFF");
        return;
    }

    if (strncmp(cmd, "#SET ECO ", 9) == 0) {
        const char *flag = cmd + 9;
        bool en = (strcmp(flag, "1") == 0 || strcmp(flag, "ON") == 0 || strcmp(flag, "on") == 0);
        setEcoMode(en);
        Serial.printf("#OK ECO=%s TXPWR=%.1fdBm\n",
                      _ecoMode ? "ON" : "OFF",
                      static_cast<int8_t>(_espNow.getTxPower()) * 0.25f);
        return;
    }

    if (strncmp(cmd, "#SET TXPWR ", 11) == 0) {
        uint32_t dbm = static_cast<uint32_t>(strtoul(cmd + 11, nullptr, 10));
        bool ok = applyTxPowerDbm(dbm);
        Serial.printf("#OK TXPWR=%.1fdBm %s\n",
                      static_cast<int8_t>(_espNow.getTxPower()) * 0.25f,
                      ok ? "OK" : "FAIL");
        return;
    }

    if (strncmp(cmd, "#PRESET ", 8) == 0) {
        const char *p = cmd + 8;
        if (strcmp(p, "idle") == 0 || strcmp(p, "IDLE") == 0) {
            _ecu.applyPreset(SimPreset::IDLE);
        } else if (strcmp(p, "cruise") == 0 || strcmp(p, "CRUISE") == 0) {
            _ecu.applyPreset(SimPreset::CRUISE);
        } else if (strcmp(p, "accel") == 0 || strcmp(p, "ACCEL") == 0) {
            _ecu.applyPreset(SimPreset::ACCEL);
        } else if (strcmp(p, "fault") == 0 || strcmp(p, "FAULT") == 0) {
            _ecu.applyPreset(SimPreset::FAULT);
        } else {
            _ecu.applyPreset(SimPreset::STOPPED);
        }
        markActivity();
        Serial.printf("#OK PRESET=%s\n", p);
        return;
    }

    char feedback[64] = {0};
    if (_ecu.handleSetCommand(cmd, feedback, sizeof(feedback))) {
        markActivity();
        Serial.println(feedback);
        return;
    }

    if (EspNowSecurityHelper::handleSerialCommand(_espNow, cmd)) {
        return;
    }

    if (strcmp(cmd, "help") == 0) {
        LOG_I(TAG, "=== LENH CAN SIMULATOR (ESP-NOW CH%u) ===", static_cast<unsigned>(_espNow.getChannel()));
        LOG_I(TAG, "  stat | mac | secstat | peer add/del/list/clear | eco on|off | tx on|off | txpwr <2|5|8|11> | rawlog on|off");
        LOG_I(TAG, "  stream <uds|obd29|obd11>");
        LOG_I(TAG, "  #PRESET <stop|idle|cruise|accel|fault>");
        LOG_I(TAG, "  #SET <RPM|SPEED|THROTTLE|COOLANT|VOLTAGE|MAP|TIMING|STFT|MIL|DTC> <val>");
        return;
    }

    if (strcmp(cmd, "stat") == 0) {
        LOG_I(TAG, "[STAT] Ch=%u | %s | ECO=%s | Pwr=%.1fdBm | Temp=%.1fC | FPS=%lu | NOW_TX=%lu Fail=%lu | RPM=%u SPD=%u BAT=%.1fV DTC=%s",
              static_cast<unsigned>(_espNow.getChannel()),
              profileToString(_profile),
              _ecoMode ? "ON" : "OFF",
              static_cast<int8_t>(_espNow.getTxPower()) * 0.25f,
              temperatureRead(),
              static_cast<unsigned long>(_lastFps),
              static_cast<unsigned long>(_espNow.getPacketsSent()),
              static_cast<unsigned long>(_espNow.getPacketsFailed()),
              static_cast<unsigned>(_ecu.getRpm()),
              static_cast<unsigned>(_ecu.getSpeed()),
              _ecu.getBatteryVoltage(),
              _ecu.getActiveDtc());
        return;
    }

    if (strcmp(cmd, "eco on") == 0) {
        setEcoMode(true);
        LOG_I(TAG, "Da BAT che do tiet kiem dien (ECO=ON, TXPwr=%.1fdBm).",
              static_cast<int8_t>(_espNow.getTxPower()) * 0.25f);
        return;
    }

    if (strcmp(cmd, "eco off") == 0) {
        setEcoMode(false);
        LOG_I(TAG, "Da TAT che do tiet kiem dien (TURBO, TXPwr=%.1fdBm).",
              static_cast<int8_t>(_espNow.getTxPower()) * 0.25f);
        return;
    }

    if (strncmp(cmd, "txpwr ", 6) == 0) {
        uint32_t dbm = static_cast<uint32_t>(strtoul(cmd + 6, nullptr, 10));
        bool ok = applyTxPowerDbm(dbm);
        LOG_I(TAG, "TX Power = %.1fdBm -> %s",
              static_cast<int8_t>(_espNow.getTxPower()) * 0.25f,
              ok ? "OK" : "FAIL");
        return;
    }

    if (strcmp(cmd, "tx on") == 0) {
        _txEnabled = true;
        markActivity();
        LOG_I(TAG, "Da BAT phat ESP-NOW.");
        return;
    }

    if (strcmp(cmd, "tx off") == 0) {
        _txEnabled = false;
        _isoTpBurstActive = false;
        LOG_I(TAG, "Da TAT phat ESP-NOW.");
        return;
    }

    if (strcmp(cmd, "rawlog on") == 0) {
        _rawLog = true;
        LOG_I(TAG, "Da BAT log tung frame CAN.");
        return;
    }

    if (strcmp(cmd, "rawlog off") == 0) {
        _rawLog = false;
        LOG_I(TAG, "Da TAT log tung frame CAN.");
        return;
    }

    if (strncmp(cmd, "stream ", 7) == 0) {
        const char *m = cmd + 7;
        if (strcmp(m, "uds") == 0) {
            _profile = SimStreamProfile::HONDA_UDS;
        } else if (strcmp(m, "obd29") == 0) {
            _profile = SimStreamProfile::OBD2_29BIT;
        } else if (strcmp(m, "obd11") == 0) {
            _profile = SimStreamProfile::OBD2_11BIT;
        } else {
            LOG_W(TAG, "Dung: stream <uds|obd29|obd11>");
            return;
        }
        _isoTpBurstActive = false;
        markActivity();
        LOG_I(TAG, "Profile=%s", profileToString(_profile));
        return;
    }

    LOG_W(TAG, "Khong ro lenh '%s'. Go 'help' de xem danh sach.", cmd);
}

void CanSimulatorNode::handleIncomingPacket(const CanPacket &packet) {
    if (packet.type != static_cast<uint8_t>(CanPacketType::SEND_RAW_CAN)) {
        return;
    }

    CanFrame req = {};
    if (!HondaCan::frameFromPacket(packet, req) || req.dlc < 2) {
        return;
    }

    if (!EspNowSecurityHelper::isAllowedRemoteCanCommand(req, EspNowSecurityHelper::isClearDtcAllowedByEnv())) {
        LOG_W(TAG, "Chan lenh TX tu xa ID=0x%lX theo chinh sach bao mat!", static_cast<unsigned long>(req.id));
        CanPacket ack = packet;
        ack.type = static_cast<uint8_t>(CanPacketType::CMD_ACK);
        ack.busState = static_cast<uint8_t>(CanBusState::RUNNING);
        ack.dlc = 0;
        ack.timestampMs = millis();
        uint8_t reqMac[CAN_MAC_LEN] = {};
        if (_espNow.getLastRxMac(reqMac)) {
            _espNow.sendPacketTo(reqMac, ack);
        } else {
            _espNow.sendPacket(ack);
        }
        return;
    }

    uint32_t now = millis();
    Serial.printf("[REQ] ID=0x%lX [%s] DLC=%u %02X %02X %02X %02X\n",
                  static_cast<unsigned long>(req.id),
                  req.extd ? "EXT" : "STD",
                  static_cast<unsigned>(req.dlc),
                  req.data[0], req.data[1],
                  (req.dlc > 2) ? req.data[2] : 0,
                  (req.dlc > 3) ? req.data[3] : 0);

    CanPacket ack = packet;
    ack.type = static_cast<uint8_t>(CanPacketType::CMD_ACK);
    ack.busState = static_cast<uint8_t>(CanBusState::RUNNING);
    ack.dlc = 1;
    ack.timestampMs = now;
    uint8_t reqMac[CAN_MAC_LEN] = {};
    if (_espNow.getLastRxMac(reqMac)) {
        _espNow.sendPacketTo(reqMac, ack);
    } else {
        _espNow.sendPacket(ack);
    }

    uint8_t pciType = (req.data[0] >> 4) & 0x0F;
    if (pciType != 0x00) {
        return;
    }

    uint8_t service = req.data[1];
    bool is29BitReq = req.extd || (req.id > 0x7FFUL);

    if (service == 0x01 && req.dlc >= 3) {
        CanFrame resp = {};
        if (_ecu.buildObdMode01Frame(req.data[2], is29BitReq, resp)) {
            emitCanFrame(resp);
        }
    } else if (service == 0x02 && req.dlc >= 3) {
        CanFrame resp = {};
        if (_ecu.buildObdMode02Frame(req.data[2], is29BitReq, resp)) {
            emitCanFrame(resp);
        }
    } else if (service == 0x03 || service == 0x07) {
        CanFrame resp = {};
        if (_ecu.buildObdDtcFrame(service, is29BitReq, resp)) {
            emitCanFrame(resp);
        }
    } else if (service == 0x04) {
        _ecu.clearDtcs();
        CanFrame resp = {};
        resp.id = is29BitReq ? FakeCanEcu::kUds29RespId : FakeCanEcu::kObd11RespId;
        resp.extd = is29BitReq;
        resp.dlc = CAN_MAX_DLC;
        memset(resp.data, 0x55, CAN_MAX_DLC);
        resp.data[0] = 0x01;
        resp.data[1] = 0x44;
        resp.timestampMs = now;
        emitCanFrame(resp);
        Serial.println("#EVENT DTC_CLEARED");
    } else if (service == 0x22 && req.dlc >= 4) {
        uint16_t did = (static_cast<uint16_t>(req.data[2]) << 8) | req.data[3];
        if (did == 0x0110) {
            startDid0110Burst(now);
        } else {
            CanFrame resp = {};
            if (_ecu.buildUdsSingleFrame(did, resp)) {
                emitCanFrame(resp);
            }
        }
    }
}

void CanSimulatorNode::handleButton(uint32_t now) {
    if (now - _lastButtonPollMs < kButtonPollMs) {
        return;
    }
    _lastButtonPollMs = now;

    bool raw = (digitalRead(PIN_BUTTON_BOOT) == HIGH);

    if (_btnLastRaw && !raw) {
        _btnPressed = true;
        _btnLongHandled = false;
        _btnPressStartMs = now;
    }

    if (_btnPressed && !raw && !_btnLongHandled && (now - _btnPressStartMs >= kLongPressMs)) {
        _btnLongHandled = true;
        uint8_t nextProf = (static_cast<uint8_t>(_profile) + 1U) % 3U;
        _profile = static_cast<SimStreamProfile>(nextProf);
        _isoTpBurstActive = false;
        markActivity();
        LOG_I(TAG, "BOOT nhan giu -> Doi Profile sang %s", profileToString(_profile));
        Serial.printf("#EVENT PROFILE %s\n", profileToString(_profile));
    }

    if (_btnPressed && raw) {
        if (!_btnLongHandled && (now - _btnPressStartMs >= kButtonPollMs)) {
            uint8_t nextPreset = (static_cast<uint8_t>(_standalonePreset) + 1U) % 5U;
            _standalonePreset = static_cast<SimPreset>(nextPreset);
            _ecu.applyPreset(_standalonePreset);
            markActivity();
            LOG_I(TAG, "BOOT bam ngan -> Preset %s (RPM=%u SPD=%u)",
                  FakeCanEcu::presetToString(_standalonePreset),
                  static_cast<unsigned>(_ecu.getRpm()),
                  static_cast<unsigned>(_ecu.getSpeed()));
            Serial.printf("#EVENT PRESET %s\n", FakeCanEcu::presetToString(_standalonePreset));
        }
        _btnPressed = false;
    }

    _btnLastRaw = raw;
}

void CanSimulatorNode::processStream(uint32_t now) {
    bool isChanging = (_lastParamChangeMs > 0) && (now - _lastParamChangeMs < kActiveWindowMs);
    bool engineOn = _ecu.isEngineRunning();

    if (_profile == SimStreamProfile::HONDA_UDS) {
        if (_isoTpBurstActive) {
            stepDid0110Burst(now);
            return;
        }

        uint32_t didInterval = kDid0110TurboMs;
        if (_ecoMode) {
            if (!engineOn) {
                didInterval = kDid0110StoppedMs;
            } else {
                didInterval = isChanging ? kDid0110EcoActiveMs : kDid0110EcoSteadyMs;
            }
        }

        if (now - _lastDid0110Ms >= didInterval) {
            _lastDid0110Ms = now;
            startDid0110Burst(now);
            return;
        }

        // Khi tắt máy ở chế độ Eco thì không cần spam aux OBD-II liên tục
        if (_ecoMode && !engineOn) {
            return;
        }

        uint32_t auxInterval = _ecoMode
                                   ? (isChanging ? kAuxEcoActiveMs : kAuxEcoSteadyMs)
                                   : kAuxTurboMs;
        if ((now - _lastDid0110Ms >= 55) && (now - _lastAuxMs >= auxInterval)) {
            _lastAuxMs = now;
            CanFrame frame = {};
            bool ok = false;
            switch (_auxStep++ % 5U) {
                case 0: ok = _ecu.buildObdMode01Frame(0x04, true, frame); break;
                case 1: ok = _ecu.buildObdMode01Frame(0x06, true, frame); break;
                case 2: ok = _ecu.buildObdMode01Frame(0x0E, true, frame); break;
                case 3: ok = _ecu.buildObdMode01Frame(0x14, true, frame); break;
                default: ok = _ecu.buildObdDtcFrame(0x03, true, frame); break;
            }
            if (ok) {
                emitCanFrame(frame);
            }
        }
        return;
    }

    uint32_t obdInterval = kObdTurboMs;
    if (_ecoMode) {
        if (!engineOn) {
            obdInterval = kObdStoppedMs;
        } else {
            obdInterval = isChanging ? kObdEcoActiveMs : kObdEcoSteadyMs;
        }
    }

    if (now - _lastObdFrameMs >= obdInterval) {
        _lastObdFrameMs = now;
        static const uint8_t kObdPids[] = {
            0x0C, 0x0D, 0x11, 0x0C, 0x05, 0x0B, 0x0C, 0x42, 0x0F, 0x04, 0x0E, 0x06, 0x14
        };
        constexpr size_t kPidCount = sizeof(kObdPids) / sizeof(kObdPids[0]);
        bool extd = (_profile == SimStreamProfile::OBD2_29BIT);

        CanFrame frame = {};
        uint8_t step = _obdStep++ % (kPidCount + 1U);
        bool ok = (step < kPidCount)
                      ? _ecu.buildObdMode01Frame(kObdPids[step], extd, frame)
                      : _ecu.buildObdDtcFrame(0x03, extd, frame);
        if (ok) {
            emitCanFrame(frame);
        }
    }
}

void CanSimulatorNode::startDid0110Burst(uint32_t now) {
    _ecu.buildDid0110IsoTpPayload(_isoTpBuf);

    CanFrame ff = {};
    ff.id = FakeCanEcu::kUds29RespId;
    ff.extd = true;
    ff.rtr = false;
    ff.dlc = CAN_MAX_DLC;
    ff.data[0] = 0x10 | ((FakeCanEcu::kDid0110TotalLen >> 8) & 0x0F);
    ff.data[1] = static_cast<uint8_t>(FakeCanEcu::kDid0110TotalLen & 0xFF);
    memcpy(&ff.data[2], _isoTpBuf, 6);
    ff.timestampMs = now;
    emitCanFrame(ff);

    _isoTpOffset = 6;
    _isoTpSeqNum = 1;
    _lastIsoTpStepMs = now;
    _isoTpBurstActive = true;
}

void CanSimulatorNode::stepDid0110Burst(uint32_t now) {
    uint32_t stepInterval = _ecoMode ? kIsoTpStepEcoMs : kIsoTpStepTurboMs;
    if (now - _lastIsoTpStepMs < stepInterval) {
        return;
    }
    _lastIsoTpStepMs = now;

    if (_isoTpOffset >= FakeCanEcu::kDid0110TotalLen) {
        _isoTpBurstActive = false;
        return;
    }

    CanFrame cf = {};
    cf.id = FakeCanEcu::kUds29RespId;
    cf.extd = true;
    cf.rtr = false;
    cf.dlc = CAN_MAX_DLC;
    memset(cf.data, 0x55, CAN_MAX_DLC);
    cf.data[0] = static_cast<uint8_t>(0x20U | (_isoTpSeqNum & 0x0FU));

    size_t rem = FakeCanEcu::kDid0110TotalLen - _isoTpOffset;
    size_t copyLen = (rem > 7U) ? 7U : rem;
    memcpy(&cf.data[1], &_isoTpBuf[_isoTpOffset], copyLen);
    cf.timestampMs = now;

    emitCanFrame(cf);

    _isoTpOffset += copyLen;
    _isoTpSeqNum = static_cast<uint8_t>((_isoTpSeqNum + 1U) & 0x0FU);
    if (_isoTpOffset >= FakeCanEcu::kDid0110TotalLen) {
        _isoTpBurstActive = false;
    }
}

void CanSimulatorNode::emitCanFrame(const CanFrame &frame) {
    _seq++;
    _totalFrames++;
    _framesThisSec++;
    _lastTxActivityMs = millis();

    CanPacket pkt = {};
    HondaCan::packetFromFrame(frame, CanBusState::RUNNING, CanMode::NORMAL, _seq, pkt);
    _espNow.sendPacket(pkt);

    if (_rawLog) {
        char hexStr[32] = {0};
        size_t off = 0;
        for (uint8_t i = 0; i < frame.dlc && i < CAN_MAX_DLC && off < sizeof(hexStr) - 4; i++) {
            off += snprintf(hexStr + off, sizeof(hexStr) - off, "%02X ", frame.data[i]);
        }
        LOG_I(TAG, "[SIM TX #%lu] ID=0x%lX [%s] DLC=%u [%s]",
              static_cast<unsigned long>(_seq),
              static_cast<unsigned long>(frame.id),
              frame.extd ? "EXT" : "STD",
              static_cast<unsigned>(frame.dlc),
              hexStr);
    }
}

void CanSimulatorNode::updateLed(uint32_t now) {
    // Active LOW trên GPIO 8: ở chế độ Eco chỉ chớp rất ngắn để tiết kiệm dòng & đỡ nóng
    if (_ecoMode) {
        if (_ecu.isMilActive()) {
            digitalWrite(PIN_LED_STATUS, (now % 1000 < 30) ? LOW : HIGH);
        } else if (_txEnabled && _ecu.isEngineRunning()) {
            digitalWrite(PIN_LED_STATUS, (now % 1000 < 20) ? LOW : HIGH);
        } else {
            digitalWrite(PIN_LED_STATUS, (now % 2000 < 20) ? LOW : HIGH);
        }
        return;
    }

    if (_txEnabled && _lastTxActivityMs > 0 && (now - _lastTxActivityMs < 150)) {
        if (_ecu.isMilActive()) {
            digitalWrite(PIN_LED_STATUS, ((now / 120) % 2 == 0) ? LOW : HIGH);
        } else if (_ecu.isEngineRunning()) {
            digitalWrite(PIN_LED_STATUS, ((now / 50) % 2 == 0) ? LOW : HIGH);
        } else {
            digitalWrite(PIN_LED_STATUS, (now % 1000 < 40) ? LOW : HIGH);
        }
    } else {
        digitalWrite(PIN_LED_STATUS, (now % 2000 < 35) ? LOW : HIGH);
    }
}

void CanSimulatorNode::pushStatLine(uint32_t now) {
    if (now - _lastStatMs < kStatPushIntervalMs) {
        return;
    }
    _lastStatMs = now;
    _lastFps = _framesThisSec;
    _framesThisSec = 0;

    if (_webUiConnected) {
        Serial.printf("#STAT FPS=%lu TX=%lu FAIL=%lu CH=%u PROFILE=%s ECO=%d TEMP=%.1f\n",
                      static_cast<unsigned long>(_lastFps),
                      static_cast<unsigned long>(_espNow.getPacketsSent()),
                      static_cast<unsigned long>(_espNow.getPacketsFailed()),
                      static_cast<unsigned>(_espNow.getChannel()),
                      profileToString(_profile),
                      _ecoMode ? 1 : 0,
                      temperatureRead());
    }
}

const char *CanSimulatorNode::profileToString(SimStreamProfile profile) {
    switch (profile) {
        case SimStreamProfile::HONDA_UDS:  return "HONDA_UDS";
        case SimStreamProfile::OBD2_29BIT: return "OBD2_29BIT";
        case SimStreamProfile::OBD2_11BIT: return "OBD2_11BIT";
        default:                           return "HONDA_UDS";
    }
}

#endif // ROLE_CAN_SIMULATOR
