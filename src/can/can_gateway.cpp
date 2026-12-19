#include "can_gateway.h"

#if defined(ROLE_CAN_READER)

#include <cstdlib>
#include <cstring>
#include "log.h"
#include "espnow_security_helper.h"

static const char *TAG = "CanGateway";
static const char *kNvsNamespace = "can_cfg";
static const char *kNvsKeyBitrate = "bitrate";
static const char *kNvsKeyMode = "mode_v2";

CanGateway::CanGateway()
    : _can(PIN_CAN_RX, PIN_CAN_TX, CanBitrate::KBPS_500, CanMode::NORMAL),
      _initialized(false),
      _activeBitrate(CanBitrate::KBPS_500),
      _activeMode(CanMode::NORMAL),
      _savedBitrate(CanBitrate::KBPS_500),
      _savedMode(CanMode::NORMAL),
      _nvsDirty(false),
      _nvsDirtySinceMs(0),
      _seq(0),
      _framesSinceLastLog(0),
      _lastHeartbeatMs(0),
      _lastDiagLogMs(0),
      _lastReinitAttemptMs(0),
      _lastTxActivityMs(0),
      _lastAutoProbeMs(0),
      _lastExternalTxMs(0),
      _autoProbeEnabled(true),
      _rawStreamLog(false),
      _autoProbeStep(0),
      _lastFrame{},
      _hasLastFrame(false),
      _liveRpm(0),
      _liveSpeed(0),
      _liveTps(0),
      _liveEct(0),
      _liveIat(0),
      _liveMap(0),
      _liveVolt(0.0f),
      _liveInj(0),
      _hasLiveData(false),
      _hasIat(false),
      _hasMap(false),
      _hasVolt(false),
      _hasInj(false),
      _has0110(false),
      _pidMapQueried(false),
      _pidMapStep(0),
      _autoUdsScanDone(true),
      _udsTriedExtSession(false),
      _poll0110Enabled(true),
      _lastPoll0110Ms(0),
      _lastAuxPollMs(0),
      _auxPollStep(0),
      _udsScanMode(UdsScanMode::IDLE),
      _udsCuratedIdx(0),
      _udsRangeCur(0),
      _udsRangeEnd(0),
      _lastUdsStepMs(0),
      _udsPendingDid(0),
      _udsHits(0),
      _udsServiceUnsupportedLogged(false),
      _udsIsoTpActive(false),
      _udsIsoTpBuf{0},
      _udsIsoTpExpectedLen(0),
      _udsIsoTpLen(0),
      _udsIsoTpSourceId(0),
      _udsSavedHits{},
      _udsSavedCount(0),
      _bootMs(0),
      _lastButtonPollMs(0),
      _btnLastRaw(HIGH),
      _btnPressed(false),
      _btnLongHandled(false),
      _btnPressStartMs(0),
      _serialBuf{0},
      _serialLen(0) {
}

CanGateway::~CanGateway() {
    end();
}

bool CanGateway::begin() {
    end();

    pinMode(PIN_LED_STATUS, OUTPUT);
    digitalWrite(PIN_LED_STATUS, HIGH); // Active LOW -> tắt LED ban đầu
    pinMode(PIN_BUTTON_BOOT, INPUT_PULLUP);

    loadConfigFromNvs();

    if (!EspNowSecurityHelper::beginSecuredNode(_espNow, CanNodeRole::CAN_READER, ESPNOW_CAN_CHANNEL, WIFI_POWER_11dBm)) {
        LOG_E(TAG, "Khởi tạo ESP-NOW Channel %u thất bại!", (unsigned)ESPNOW_CAN_CHANNEL);
    } else {
        if (getCpuFrequencyMhz() != 80) {
            setCpuFrequencyMhz(80);
        }
        LOG_I(TAG, "ESP-NOW sẵn sàng: Channel %u | CPU=%lu MHz | TXPwr=%.1f dBm | Sec=%s",
              (unsigned)_espNow.getChannel(),
              static_cast<unsigned long>(getCpuFrequencyMhz()),
              static_cast<int8_t>(_espNow.getTxPower()) * 0.25f,
              _espNow.isSecurityEnabled() ? "ON" : "OFF");
    }

    // Bắc cầu 2 chiều: nhận lệnh SEND_RAW_CAN đã xác thực từ Dashboard và đẩy ra CAN Bus (khi ở NORMAL mode)
    _espNow.onPacket([this](const CanPacket &packet) {
        if (packet.type != static_cast<uint8_t>(CanPacketType::SEND_RAW_CAN)) {
            return;
        }

        _lastExternalTxMs = millis();

        CanFrame txFrame = {};
        bool ok = false;
        if (HondaCan::frameFromPacket(packet, txFrame)) {
            if (!EspNowSecurityHelper::isAllowedRemoteCanCommand(txFrame, EspNowSecurityHelper::isClearDtcAllowedByEnv())) {
                LOG_W(TAG, "Chặn lệnh TX từ xa ID=0x%lX theo chính sách bảo mật!", (unsigned long)txFrame.id);
            } else {
                bool useSingleShot = (_can.getTxErrorCounter() >= 64);
                ok = _can.sendFrame(txFrame, 10, useSingleShot);
                if (!ok && _activeMode != CanMode::NORMAL) {
                    LOG_W(TAG, "Bỏ qua lệnh TX ID=0x%lX vì Reader đang ở LISTEN_ONLY mode.", (unsigned long)txFrame.id);
                }
            }
        }

        CanPacket ack = packet;
        ack.type = static_cast<uint8_t>(CanPacketType::CMD_ACK);
        ack.busState = static_cast<uint8_t>(_can.getState());
        ack.dlc = ok ? 1 : 0;
        ack.timestampMs = millis();
        uint8_t reqMac[CAN_MAC_LEN] = {};
        if (_espNow.getLastRxMac(reqMac)) {
            _espNow.sendPacketTo(reqMac, ack);
        } else {
            _espNow.sendPacket(ack);
        }
    });

    // Nhận frame thô từ TWAI -> đóng gói nguyên vẹn CanPacket bắn thẳng qua ESP-NOW
    _can.onRawFrame([this](const CanFrame &frame) {
        _seq++;
        _framesSinceLastLog++;
        _lastFrame = frame;
        _hasLastFrame = true;
        _lastTxActivityMs = frame.timestampMs;

        updateLivePreview(frame);
        handleUdsResponse(frame);

        if (_rawStreamLog) {
            char hexStr[32] = {0};
            size_t off = 0;
            for (uint8_t i = 0; i < frame.dlc && i < CAN_MAX_DLC && off < sizeof(hexStr) - 4; i++) {
                off += snprintf(hexStr + off, sizeof(hexStr) - off, "%02X ", frame.data[i]);
            }
            LOG_I(TAG, "[RAW #%lu] %03lX [%s] DLC=%u [%s]",
                  static_cast<unsigned long>(_seq),
                  static_cast<unsigned long>(frame.id),
                  frame.extd ? "EXT" : "STD",
                  frame.dlc,
                  hexStr);
        }

        CanPacket packet = {};
        HondaCan::packetFromFrame(frame, _can.getState(), _can.getMode(), _seq, packet);
        _espNow.sendPacket(packet);
    });

    _can.onStateChange([](CanBusState newState, CanBusState oldState) {
        LOG_I(TAG, "[CAN State] %s -> %s",
              HondaCan::stateToString(oldState),
              HondaCan::stateToString(newState));
    });

    bool canOk = _can.begin(_activeBitrate, _activeMode);
    if (!canOk) {
        LOG_E(TAG, "Khởi tạo TWAI CAN thất bại (RX=GPIO %d, TX=GPIO %d). Sẽ tự thử lại.",
              PIN_CAN_RX, PIN_CAN_TX);
    } else {
        LOG_I(TAG, "TWAI CAN sẵn sàng: %lu bps | Mode=%s | RX=GPIO %d, TX=GPIO %d",
              static_cast<unsigned long>(_activeBitrate),
              modeToString(_activeMode),
              PIN_CAN_RX,
              PIN_CAN_TX);
    }

    uint32_t now = millis();
    _bootMs = now;
    _lastHeartbeatMs = now;
    _lastDiagLogMs = now;
    _lastReinitAttemptMs = now;
    _lastAutoProbeMs = 0;
    _lastExternalTxMs = 0;
    _initialized = true;
    return canOk;
}

void CanGateway::end() {
    if (_initialized) {
        _can.end();
        _espNow.end();
        digitalWrite(PIN_LED_STATUS, HIGH);
        _initialized = false;
    }
}

void CanGateway::update() {
    if (!_initialized) {
        return;
    }

    uint32_t now = millis();

    // 1. Đọc CAN frame & xử lý cảnh báo/tự phục hồi Bus-Off (non-blocking)
    _can.update();

    // Tự phục hồi nếu TWAI lỗi khởi tạo phần cứng ban đầu
    if (_can.getState() == CanBusState::ERROR && (now - _lastReinitAttemptMs >= kReinitIntervalMs)) {
        _lastReinitAttemptMs = now;
        LOG_W(TAG, "Thử khởi tạo lại TWAI CAN driver...");
        _can.begin(_activeBitrate, _activeMode);
    }

    // 2. Rút hàng đợi ESP-NOW RX an toàn trên luồng chính
    _espNow.update();

    // Nếu xe tắt khóa > 4s rồi bật lại -> reset cờ để tự quét lại Supported PIDs / DID 0x0110 khi kết nối mới
    if (_hasLastFrame && _lastTxActivityMs > 0 && (now - _lastTxActivityMs >= kKeyOffResetMs) &&
        _can.getTxErrorCounter() >= 120) {
        _pidMapQueried = false;
        _pidMapStep = 0;
        _has0110 = false;
        _hasLastFrame = false;
    }

    // 2b. Nếu đang quét UDS Mode 22 thì chạy máy trạng thái UDS, ngược lại chạy AutoProbe OBD-II
    if (_udsScanMode != UdsScanMode::IDLE) {
        processUdsScan(now);
    } else {
        processAutoProbe(now);
    }

    // 3. Phát Heartbeat định kỳ để Dashboard luôn nắm được trạng thái Reader & Bitrate
    if (now - _lastHeartbeatMs >= kHeartbeatIntervalMs) {
        _lastHeartbeatMs = now;
        _espNow.sendHeartbeat(_can.getState(), _activeBitrate, _activeMode, _can.getRxCount());
    }

    // 4. Xử lý nút BOOT, lệnh Serial debug, lưu NVS có debounce, LED và log thống kê
    handleButton(now);
    handleSerialInput();
    processNvsSave(now);
    updateLed(now);
    logDiagnostics(now);
}

void CanGateway::loadConfigFromNvs() {
    if (!_prefs.begin(kNvsNamespace, true)) {
        _activeBitrate = CanBitrate::KBPS_500;
        _activeMode = CanMode::NORMAL;
        _savedBitrate = _activeBitrate;
        _savedMode = _activeMode;
        return;
    }

    uint32_t storedRate = _prefs.getUInt(kNvsKeyBitrate, static_cast<uint32_t>(CanBitrate::KBPS_500));
    uint8_t storedMode = _prefs.getUChar(kNvsKeyMode, static_cast<uint8_t>(CanMode::NORMAL));
    _prefs.end();

    if (!isValidBitrate(storedRate, _activeBitrate)) {
        _activeBitrate = CanBitrate::KBPS_500;
    }
    _activeMode = (storedMode == static_cast<uint8_t>(CanMode::LISTEN_ONLY))
                      ? CanMode::LISTEN_ONLY
                      : CanMode::NORMAL;

    _savedBitrate = _activeBitrate;
    _savedMode = _activeMode;
}

void CanGateway::scheduleNvsSave() {
    _nvsDirty = true;
    _nvsDirtySinceMs = millis();
}

void CanGateway::processNvsSave(uint32_t now) {
    if (!_nvsDirty || (now - _nvsDirtySinceMs < kNvsDebounceMs)) {
        return;
    }

    _nvsDirty = false;
    if (_activeBitrate == _savedBitrate && _activeMode == _savedMode) {
        return;
    }

    if (_prefs.begin(kNvsNamespace, false)) {
        if (_activeBitrate != _savedBitrate) {
            _prefs.putUInt(kNvsKeyBitrate, static_cast<uint32_t>(_activeBitrate));
            _savedBitrate = _activeBitrate;
        }
        if (_activeMode != _savedMode) {
            _prefs.putUChar(kNvsKeyMode, static_cast<uint8_t>(_activeMode));
            _savedMode = _activeMode;
        }
        _prefs.end();
        LOG_I(TAG, "Đã lưu cấu hình NVS: %lu bps | Mode=%s",
              static_cast<unsigned long>(_savedBitrate),
              modeToString(_savedMode));
    } else {
        LOG_W(TAG, "Không mở được NVS để lưu cấu hình!");
    }
}

void CanGateway::handleButton(uint32_t now) {
    if (now - _lastButtonPollMs < kButtonPollMs) {
        return;
    }
    _lastButtonPollMs = now;

    bool raw = (digitalRead(PIN_BUTTON_BOOT) == HIGH);

    // Phát hiện cạnh nhấn xuống (Active LOW)
    if (_btnLastRaw && !raw) {
        _btnPressed = true;
        _btnLongHandled = false;
        _btnPressStartMs = now;
    }

    if (_btnPressed && !raw && !_btnLongHandled && (now - _btnPressStartMs >= kLongPressMs)) {
        _btnLongHandled = true;
        toggleMode();
    }

    // Nhả nút trước ngưỡng long press -> đổi bitrate vòng tròn
    if (_btnPressed && raw) {
        if (!_btnLongHandled && (now - _btnPressStartMs >= kButtonPollMs)) {
            cycleBitrate();
        }
        _btnPressed = false;
    }

    _btnLastRaw = raw;
}

void CanGateway::handleSerialInput() {
    while (Serial.available() > 0) {
        int ch = Serial.read();
        if (ch < 0) {
            break;
        }

        if (ch == '\r' || ch == '\n') {
            if (_serialLen > 0) {
                _serialBuf[_serialLen] = '\0';
                executeSerialCommand(_serialBuf);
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

void CanGateway::executeSerialCommand(const char *cmd) {
    if (cmd == nullptr || cmd[0] == '\0') {
        return;
    }

    if (EspNowSecurityHelper::handleSerialCommand(_espNow, cmd)) {
        return;
    }

    if (strcmp(cmd, "help") == 0) {
        LOG_I(TAG, "Lệnh: help | stat | mac | secstat | peer add/del/list/clear | reset | rate <125|250|500|1000> | mode <listen|normal> | autoprobe <on|off> | rawlog <on|off> | d110 <on|off> | uds <did> | udsscan [start end] | udshits | udsstop | udssess <01|03> | tx <id> [b...]");
        return;
    }

    if (strcmp(cmd, "d110 on") == 0) {
        _poll0110Enabled = true;
        LOG_I(TAG, "[UDS] Da BAT tu dong doc DID 0x0110 (56B) moi 500ms.");
        return;
    }

    if (strcmp(cmd, "d110 off") == 0) {
        _poll0110Enabled = false;
        LOG_I(TAG, "[UDS] Da TAT tu dong doc DID 0x0110.");
        return;
    }

    if (strcmp(cmd, "udshits") == 0) {
        printUdsHitsSummary();
        return;
    }

    if (strcmp(cmd, "udsstop") == 0) {
        _udsScanMode = UdsScanMode::IDLE;
        _udsIsoTpActive = false;
        LOG_I(TAG, "[UDS] Đã dừng quét Mode 22 (Hits=%u).", _udsHits);
        return;
    }

    if (strncmp(cmd, "udssess ", 8) == 0) {
        uint8_t sess = static_cast<uint8_t>(strtoul(cmd + 8, nullptr, 16));
        uint8_t req[CAN_MAX_DLC] = { 0x02, 0x10, sess, 0x55, 0x55, 0x55, 0x55, 0x55 };
        bool ok = _can.sendFrame(kUdsTargetTxId, req, CAN_MAX_DLC, true, false, 5, true);
        LOG_I(TAG, "[UDS] Gửi DiagnosticSession 0x10 0x%02X -> %s", sess, ok ? "OK" : "FAIL");
        return;
    }

    if (strncmp(cmd, "uds ", 4) == 0) {
        uint16_t did = static_cast<uint16_t>(strtoul(cmd + 4, nullptr, 16));
        sendUdsReadDid(did);
        LOG_I(TAG, "[UDS] Gửi Mode 22 DID=0x%04X tới 0x%08lX", did, static_cast<unsigned long>(kUdsTargetTxId));
        return;
    }

    if (strcmp(cmd, "udsscan") == 0) {
        _udsScanMode = UdsScanMode::CURATED;
        _udsCuratedIdx = 0;
        _udsHits = 0;
        _udsSavedCount = 0;
        _udsServiceUnsupportedLogged = false;
        _udsIsoTpActive = false;
        _lastUdsStepMs = 0;
        LOG_I(TAG, "[UDS] Bắt đầu quét các DID phổ biến (F4xx, F1xx, 00xx, 01xx, 10xx, 11xx, 20xx, D0xx)...");
        return;
    }

    if (strncmp(cmd, "udsscan ", 8) == 0) {
        char copy[32];
        strncpy(copy, cmd + 8, sizeof(copy) - 1);
        copy[sizeof(copy) - 1] = '\0';
        char *t1 = strtok(copy, " ");
        char *t2 = strtok(nullptr, " ");
        if (t1 == nullptr || t2 == nullptr) {
            LOG_W(TAG, "Cú pháp: udsscan <start_hex> <end_hex> (vd: udsscan 0000 01FF)");
            return;
        }
        uint32_t s = strtoul(t1, nullptr, 16) & 0xFFFFUL;
        uint32_t e = strtoul(t2, nullptr, 16) & 0xFFFFUL;
        if (e < s) {
            uint32_t tmp = s;
            s = e;
            e = tmp;
        }
        _udsScanMode = UdsScanMode::RANGE;
        _udsRangeCur = s;
        _udsRangeEnd = e;
        _udsHits = 0;
        _udsSavedCount = 0;
        _udsServiceUnsupportedLogged = false;
        _udsIsoTpActive = false;
        _lastUdsStepMs = 0;
        LOG_I(TAG, "[UDS] Bắt đầu quét dải DID 0x%04lX .. 0x%04lX (%lu DIDs)...",
              static_cast<unsigned long>(s),
              static_cast<unsigned long>(e),
              static_cast<unsigned long>(e - s + 1));
        return;
    }

    if (strcmp(cmd, "rawlog on") == 0) {
        _rawStreamLog = true;
        LOG_I(TAG, "Đã BẬT in từng frame RAW.");
        return;
    }

    if (strcmp(cmd, "rawlog off") == 0) {
        _rawStreamLog = false;
        LOG_I(TAG, "Đã TẮT in từng frame RAW (chỉ đính kèm vào dòng LIVE).");
        return;
    }

    if (strcmp(cmd, "autoprobe on") == 0) {
        _autoProbeEnabled = true;
        _lastAutoProbeMs = 0;
        LOG_I(TAG, "Đã BẬT tự động gửi OBD-II 0x7DF khi rảnh.");
        return;
    }

    if (strcmp(cmd, "autoprobe off") == 0) {
        _autoProbeEnabled = false;
        LOG_I(TAG, "Đã TẮT tự động gửi OBD-II 0x7DF.");
        return;
    }

    if (strcmp(cmd, "stat") == 0) {
        LOG_I(TAG, "[STAT] CPU=%luMHz Temp=%.1fC Pwr=%.1fdBm | State=%s | %lu bps | Mode=%s | RX=%lu | TX=%lu Fail=%lu | Missed=%lu | TEC=%lu REC=%lu | NOW TX=%lu Fail=%lu",
              static_cast<unsigned long>(getCpuFrequencyMhz()),
              temperatureRead(),
              static_cast<int8_t>(_espNow.getTxPower()) * 0.25f,
              HondaCan::stateToString(_can.getState()),
              static_cast<unsigned long>(_activeBitrate),
              modeToString(_activeMode),
              static_cast<unsigned long>(_can.getRxCount()),
              static_cast<unsigned long>(_can.getTxCount()),
              static_cast<unsigned long>(_can.getTxFailedCount()),
              static_cast<unsigned long>(_can.getRxMissedCount()),
              static_cast<unsigned long>(_can.getTxErrorCounter()),
              static_cast<unsigned long>(_can.getRxErrorCounter()),
              static_cast<unsigned long>(_espNow.getPacketsSent()),
              static_cast<unsigned long>(_espNow.getPacketsFailed()));
        return;
    }

    if (strncmp(cmd, "txpwr ", 6) == 0) {
        uint32_t dbm = static_cast<uint32_t>(strtoul(cmd + 6, nullptr, 10));
        wifi_power_t pwr = WIFI_POWER_11dBm;
        if (dbm <= 8)       pwr = WIFI_POWER_8_5dBm;
        else if (dbm <= 11) pwr = WIFI_POWER_11dBm;
        else if (dbm <= 15) pwr = WIFI_POWER_15dBm;
        else                pwr = WIFI_POWER_19_5dBm;

        bool ok = _espNow.setTxPower(pwr);
        LOG_I(TAG, "Đặt WiFi TX Power=%.1f dBm -> %s",
              static_cast<int8_t>(_espNow.getTxPower()) * 0.25f,
              ok ? "OK" : "FAIL");
        return;
    }

    if (strcmp(cmd, "reset") == 0) {
        LOG_I(TAG, "Khởi động lại TWAI CAN driver theo yêu cầu...");
        _can.begin(_activeBitrate, _activeMode);
        return;
    }

    if (strncmp(cmd, "rate ", 5) == 0) {
        uint32_t kbps = static_cast<uint32_t>(strtoul(cmd + 5, nullptr, 10));
        CanBitrate newRate = CanBitrate::KBPS_500;
        if (isValidBitrate(kbps * 1000UL, newRate)) {
            applyCanConfig(newRate, _activeMode);
            scheduleNvsSave();
        } else {
            LOG_W(TAG, "Bitrate không hợp lệ. Chọn: 125, 250, 500 hoặc 1000.");
        }
        return;
    }

    if (strcmp(cmd, "mode listen") == 0) {
        applyCanConfig(_activeBitrate, CanMode::LISTEN_ONLY);
        scheduleNvsSave();
        return;
    }

    if (strcmp(cmd, "mode normal") == 0) {
        applyCanConfig(_activeBitrate, CanMode::NORMAL);
        scheduleNvsSave();
        return;
    }

    if (strncmp(cmd, "tx ", 3) == 0) {
        if (_activeMode != CanMode::NORMAL) {
            LOG_W(TAG, "Chuyển sang 'mode normal' trước khi gửi CAN frame!");
            return;
        }

        char copy[64];
        strncpy(copy, cmd + 3, sizeof(copy) - 1);
        copy[sizeof(copy) - 1] = '\0';

        char *tok = strtok(copy, " ");
        if (tok == nullptr) {
            LOG_W(TAG, "Cú pháp: tx <hex_id> [b0 b1 ... b7]");
            return;
        }

        uint32_t canId = static_cast<uint32_t>(strtoul(tok, nullptr, 16));
        bool isExtd = (canId > 0x7FF);
        uint8_t data[CAN_MAX_DLC] = {0};
        uint8_t dlc = 0;

        while ((tok = strtok(nullptr, " ")) != nullptr && dlc < CAN_MAX_DLC) {
            data[dlc++] = static_cast<uint8_t>(strtoul(tok, nullptr, 16));
        }

        bool ok = _can.sendFrame(canId, data, dlc, isExtd, false);
        LOG_I(TAG, "CAN TX ID=0x%lX (%s) DLC=%u -> %s",
              static_cast<unsigned long>(canId),
              isExtd ? "EXT" : "STD",
              dlc,
              ok ? "OK" : "FAIL");
        return;
    }

    LOG_W(TAG, "Không rõ lệnh '%s'. Gõ 'help' để xem danh sách lệnh.", cmd);
}

void CanGateway::processAutoProbe(uint32_t now) {
    if (!_autoProbeEnabled || _activeMode != CanMode::NORMAL || !_can.isRunning()) {
        return;
    }

    // Nếu Dashboard đang gửi lệnh SEND_RAW_CAN chủ động -> nhường hoàn toàn cho Dashboard
    if (_lastExternalTxMs > 0 && (now - _lastExternalTxMs < kExternalTxYieldMs)) {
        return;
    }

    bool busHealthyAndLive = (_hasLastFrame && (now - _lastTxActivityMs < 2000));
    uint32_t intervalMs = busHealthyAndLive ? kProbeFastMs : kProbeIdleMs;

    if (now - _lastAutoProbeMs < intervalMs) {
        return;
    }
    _lastAutoProbeMs = now;

    // Dùng Single-Shot (ss=1) để không bị treo/nóng khi bus chưa ACK
    if (_can.getRxCount() == 0) {
        struct ProbeTarget {
            uint32_t id;
            bool extd;
            uint8_t pciLen;
            uint8_t b1;
            uint8_t b2;
            uint8_t b3;
        };
        static const ProbeTarget kDiscoveryProbes[] = {
            { kUdsTargetTxId, true,  3, 0x22, 0x01, 0x10 }, // Honda Euro 5 29-bit UDS DID 0x0110 (ưu tiên số 1)
            { 0x18DB33F1UL,   true,  2, 0x01, 0x00, 0x55 }, // OBD-II 29-bit Functional (ISO 15765-4)
            { 0x7DF,          false, 2, 0x01, 0x00, 0x55 }, // OBD-II 11-bit Functional
            { 0x18DB33F1UL,   true,  2, 0x01, 0x0C, 0x55 }, // OBD-II 29-bit RPM
            { 0x7DF,          false, 2, 0x01, 0x0C, 0x55 }  // OBD-II 11-bit RPM
        };
        const ProbeTarget &t = kDiscoveryProbes[_autoProbeStep % 5];
        _autoProbeStep++;

        uint8_t req[CAN_MAX_DLC] = { t.pciLen, t.b1, t.b2, t.b3, 0x55, 0x55, 0x55, 0x55 };
        _can.sendFrame(t.id, req, CAN_MAX_DLC, t.extd, false, 5, true);
    } else if (!_pidMapQueried) {
        // Quét nhanh 3 bảng Supported PIDs (0x00, 0x20, 0x40) một lần để biết xe hỗ trợ những gì
        static const uint8_t kMapPids[] = { 0x00, 0x20, 0x40 };
        uint8_t pid = kMapPids[_pidMapStep++];
        if (_pidMapStep >= 3) {
            _pidMapQueried = true;
        }
        uint8_t req[CAN_MAX_DLC] = { 0x02, 0x01, pid, 0x55, 0x55, 0x55, 0x55, 0x55 };
        _can.sendFrame(_lastFrame.extd ? 0x18DB33F1UL : 0x7DF, req, CAN_MAX_DLC, _lastFrame.extd, false, 5, true);
    } else {
        // Nếu SH350i hỗ trợ DID 0x0110 (56B chứa đủ tất cả cảm biến + ắc quy), đọc trực tiếp 0x0110 định kỳ
        if (_poll0110Enabled && _has0110 && _lastFrame.extd) {
            if (now - _lastPoll0110Ms >= kPoll0110IntervalMs) {
                _lastPoll0110Ms = now;
                sendUdsReadDid(0x0110);
                return;
            }
            // Xen kẽ vào khoảng trống giữa 2 lần đọc 0x0110 để lấy thêm Load, STFT, Timing & DTC
            if (!_udsIsoTpActive && (now - _lastPoll0110Ms >= 65) && (now - _lastAuxPollMs >= kAuxPollIntervalMs)) {
                _lastAuxPollMs = now;
                uint8_t step = _auxPollStep++ % 5;
                uint8_t req[CAN_MAX_DLC] = { 0x02, 0x01, 0x04, 0x55, 0x55, 0x55, 0x55, 0x55 };
                if (step == 0) {
                    req[2] = 0x04; // Engine Load
                } else if (step == 1) {
                    req[2] = 0x06; // STFT
                } else if (step == 2) {
                    req[2] = 0x0E; // Timing Advance
                } else if (step == 3) {
                    req[0] = 0x01;
                    req[1] = 0x03; // Stored DTCs
                    req[2] = 0x55;
                } else {
                    req[0] = 0x01;
                    req[1] = 0x07; // Pending DTCs
                    req[2] = 0x55;
                }
                _can.sendFrame(0x18DB33F1UL, req, CAN_MAX_DLC, true, false, 5, true);
            }
            return;
        }

        // Dự phòng: xen kẽ đọc 0x0110 mỗi 500ms hoặc quét OBD-II Mode 01
        if (_poll0110Enabled && _lastFrame.extd && (now - _lastPoll0110Ms >= 500)) {
            _lastPoll0110Ms = now;
            sendUdsReadDid(0x0110);
            return;
        }

        static const uint8_t kPollPids[] = { 0x0C, 0x11, 0x0C, 0x0D, 0x05, 0x0F, 0x0B, 0x04, 0x0E, 0x06 };
        uint8_t pid = kPollPids[_autoProbeStep % (sizeof(kPollPids) / sizeof(kPollPids[0]))];
        _autoProbeStep++;

        uint8_t req[CAN_MAX_DLC] = { 0x02, 0x01, pid, 0x55, 0x55, 0x55, 0x55, 0x55 };
        _can.sendFrame(_lastFrame.extd ? 0x18DB33F1UL : 0x7DF, req, CAN_MAX_DLC, _lastFrame.extd, false, 5, true);
    }
}

void CanGateway::sendUdsReadDid(uint16_t did) {
    _udsPendingDid = did;
    _udsIsoTpActive = false;
    _udsIsoTpLen = 0;
    uint8_t req[CAN_MAX_DLC] = {
        0x03, 0x22,
        static_cast<uint8_t>((did >> 8) & 0xFF),
        static_cast<uint8_t>(did & 0xFF),
        0x55, 0x55, 0x55, 0x55
    };
    _can.sendFrame(kUdsTargetTxId, req, CAN_MAX_DLC, true, false, 5, true);
}

void CanGateway::processUdsScan(uint32_t now) {
    if (_activeMode != CanMode::NORMAL || !_can.isRunning()) {
        return;
    }
    if (now - _lastUdsStepMs < kUdsScanIntervalMs) {
        return;
    }
    _lastUdsStepMs = now;

    // Danh sách DID trọng tâm cho UDS / Honda Euro 5
    static const uint16_t kCuratedDids[] = {
        // ISO 14229 mapped OBD-II (0xF4xx: 0xF442 = Control Module Voltage!)
        0xF405, 0xF40B, 0xF40C, 0xF40D, 0xF40F, 0xF411, 0xF442,
        // Standard ECU Identification (0xF1xx)
        0xF180, 0xF186, 0xF187, 0xF189, 0xF18A, 0xF18C, 0xF190, 0xF191, 0xF192, 0xF194, 0xF195, 0xF197,
        // Honda / Keihin common tables & data DIDs
        0x0000, 0x0001, 0x0002, 0x0003, 0x0004, 0x0005, 0x0010, 0x0011, 0x0017, 0x0020, 0x00D0, 0x00D1,
        0x0100, 0x0101, 0x0102, 0x0103, 0x0104, 0x0105, 0x0106, 0x0107, 0x0108, 0x0109, 0x010A, 0x010B,
        0x010C, 0x010D, 0x010E, 0x010F, 0x0110, 0x0111, 0x0112, 0x0113, 0x0114, 0x0115,
        0x0120, 0x0130, 0x0140, 0x0150, 0x0160, 0x0170, 0x0180, 0x0190, 0x01A0, 0x01B0, 0x01C0, 0x01D0, 0x01E0, 0x01F0,
        0x0200, 0x0201, 0x0202, 0x0203, 0x0204, 0x0205,
        0x0300, 0x0301, 0x0302, 0x0303, 0x0304, 0x0305,
        0x1000, 0x1001, 0x1002, 0x1003, 0x1004, 0x1005, 0x1010, 0x1011, 0x1020,
        0x1100, 0x1101, 0x1102, 0x1110, 0x1111,
        0x2000, 0x2001, 0x2002, 0x2010, 0x2011,
        0x3000, 0x3001, 0x4000, 0x4001,
        0xD000, 0xD001, 0xD100, 0xD101
    };
    static constexpr size_t kCuratedCount = sizeof(kCuratedDids) / sizeof(kCuratedDids[0]);

    if (_udsScanMode == UdsScanMode::CURATED) {
        if (_udsCuratedIdx >= kCuratedCount) {
            _udsScanMode = UdsScanMode::IDLE;
            LOG_I(TAG, "[UDS] Hoan tat quet DID pho bien! Tong phan hoi duong: %u", _udsHits);
            printUdsHitsSummary();
            return;
        }
        sendUdsReadDid(kCuratedDids[_udsCuratedIdx++]);
    } else if (_udsScanMode == UdsScanMode::RANGE) {
        if (_udsRangeCur > _udsRangeEnd) {
            _udsScanMode = UdsScanMode::IDLE;
            LOG_I(TAG, "[UDS] Hoan tat quet dai DID! Tong phan hoi duong: %u", _udsHits);
            printUdsHitsSummary();
            return;
        }
        if ((_udsRangeCur & 0xFF) == 0 && _udsRangeCur != 0) {
            LOG_I(TAG, "[UDS] Đang quét tới 0x%04lX...", static_cast<unsigned long>(_udsRangeCur));
        }
        sendUdsReadDid(static_cast<uint16_t>(_udsRangeCur++));
    }
}

void CanGateway::handleUdsResponse(const CanFrame &frame) {
    bool isUds29 = (frame.extd && (frame.id & 0xFFFFFF00UL) == 0x18DAF100UL);
    bool isObd11 = (!frame.extd && frame.id >= 0x7E8 && frame.id <= 0x7EF);
    if ((!isUds29 && !isObd11) || frame.dlc < 2) {
        return;
    }

    uint8_t pciType = (frame.data[0] >> 4) & 0x0F;

    // 1. ISO-TP First Frame (multi-frame > 7 bytes): tự động gửi Flow Control 0x30 cho mọi ECU (DID, DTC, VIN...)
    if (pciType == 0x01 && frame.dlc >= 3) {
        uint16_t totalLen = (static_cast<uint16_t>(frame.data[0] & 0x0F) << 8) | frame.data[1];
        _udsIsoTpActive = true;
        _udsIsoTpSourceId = frame.id;
        _udsIsoTpExpectedLen = (totalLen > sizeof(_udsIsoTpBuf))
                                   ? static_cast<uint8_t>(sizeof(_udsIsoTpBuf))
                                   : static_cast<uint8_t>(totalLen);
        uint8_t copyNow = (frame.dlc > 2) ? (frame.dlc - 2) : 0;
        if (copyNow > _udsIsoTpExpectedLen) copyNow = _udsIsoTpExpectedLen;
        memcpy(_udsIsoTpBuf, &frame.data[2], copyNow);
        _udsIsoTpLen = copyNow;

        if (_activeMode == CanMode::NORMAL) {
            uint32_t fcTxId = isUds29 ? (0x18DA00F1UL | ((frame.id & 0xFFUL) << 8)) : (frame.id - 8UL);
            uint8_t fc[CAN_MAX_DLC] = { 0x30, 0x00, 0x00, 0x55, 0x55, 0x55, 0x55, 0x55 };
            _can.sendFrame(fcTxId, fc, CAN_MAX_DLC, isUds29, false, 5, true);
        }
        return;
    }

    // 2. ISO-TP Consecutive Frame (0x21, 0x22...)
    if (pciType == 0x02 && _udsIsoTpActive && frame.id == _udsIsoTpSourceId) {
        uint8_t copyNow = (frame.dlc > 1) ? (frame.dlc - 1) : 0;
        if (_udsIsoTpLen + copyNow > _udsIsoTpExpectedLen) {
            copyNow = _udsIsoTpExpectedLen - _udsIsoTpLen;
        }
        if (copyNow > 0) {
            memcpy(_udsIsoTpBuf + _udsIsoTpLen, &frame.data[1], copyNow);
            _udsIsoTpLen += copyNow;
        }
        if (_udsIsoTpLen >= _udsIsoTpExpectedLen) {
            _udsIsoTpActive = false;
            if (_udsIsoTpLen >= 4 && _udsIsoTpBuf[0] == 0x62) {
                _udsHits++;
                uint16_t did = (static_cast<uint16_t>(_udsIsoTpBuf[1]) << 8) | _udsIsoTpBuf[2];
                uint8_t payloadLen = _udsIsoTpLen - 3;
                recordUdsHit(did, &_udsIsoTpBuf[3], payloadLen);
                if (did == 0x0110) {
                    decodeDid0110(&_udsIsoTpBuf[3], payloadLen);
                }
                if (_udsScanMode != UdsScanMode::IDLE || did != 0x0110) {
                    char hexStr[200] = {0};
                    size_t off = 0;
                    for (uint8_t i = 3; i < _udsIsoTpLen && off < sizeof(hexStr) - 4; i++) {
                        off += snprintf(hexStr + off, sizeof(hexStr) - off, "%02X ", _udsIsoTpBuf[i]);
                    }
                    LOG_I(TAG, "[UDS MULTI] DID=0x%04X (%uB) -> [ %s]", did, payloadLen, hexStr);
                }
            }
        }
        return;
    }

    if (!isUds29 || frame.dlc < 3) {
        return;
    }

    // 3. Single Frame Response
    if (pciType != 0x00) {
        return;
    }

    uint8_t sfLen = frame.data[0] & 0x0F;
    if (sfLen < 3) {
        return;
    }

    // Positive UDS Mode 22 response: 62 <DID_H> <DID_L> <data...>
    if (frame.data[1] == 0x62 && sfLen >= 4) {
        _udsHits++;
        uint16_t did = (static_cast<uint16_t>(frame.data[2]) << 8) | frame.data[3];
        uint8_t payloadLen = sfLen - 3;
        if (payloadLen > frame.dlc - 4) {
            payloadLen = frame.dlc - 4;
        }
        recordUdsHit(did, &frame.data[4], payloadLen);
        char hexStr[32] = {0};
        size_t off = 0;
        for (uint8_t i = 0; i < payloadLen && off < sizeof(hexStr) - 4; i++) {
            off += snprintf(hexStr + off, sizeof(hexStr) - off, "%02X ", frame.data[4 + i]);
        }
        LOG_I(TAG, "[UDS HIT] ID=0x%08lX DID=0x%04X (%uB) -> [ %s]",
              static_cast<unsigned long>(frame.id),
              did,
              payloadLen,
              hexStr);
        return;
    }

    // Negative Response cho Mode 10 (DiagnosticSessionControl): 7F 10 <NRC>
    if (frame.data[1] == 0x7F && frame.data[2] == 0x10 && sfLen >= 3) {
        LOG_W(TAG, "[UDS] Tu choi Session 0x10 (NRC=0x%02X). Dung quet Mode 22.", frame.data[3]);
        _udsScanMode = UdsScanMode::IDLE;
        return;
    }

    // Negative Response for Mode 22: 7F 22 <NRC>
    if (frame.data[1] == 0x7F && frame.data[2] == 0x22 && sfLen >= 3) {
        uint8_t nrc = frame.data[3];
        if (nrc == 0x31) {
            // RequestOutOfRange -> bỏ qua cho đỡ rác log khi scan
            return;
        }
        if (nrc == 0x11 || nrc == 0x7E || nrc == 0x7F) {
            if (_udsScanMode != UdsScanMode::IDLE && !_udsTriedExtSession) {
                _udsTriedExtSession = true;
                _udsCuratedIdx = 0;
                uint8_t sessReq[CAN_MAX_DLC] = { 0x02, 0x10, 0x03, 0x55, 0x55, 0x55, 0x55, 0x55 };
                _can.sendFrame(kUdsTargetTxId, sessReq, CAN_MAX_DLC, true, false, 5, true);
                LOG_W(TAG, "[UDS] Mode 22 bi tu choi (NRC=0x%02X) -> Thu Session 0x10 0x03...", nrc);
                return;
            }
            if (!_udsServiceUnsupportedLogged) {
                _udsServiceUnsupportedLogged = true;
                LOG_W(TAG, "[UDS] ECU khong ho tro Mode 0x22 (NRC=0x%02X). Quay lai LIVE.", nrc);
            }
            if (_udsScanMode != UdsScanMode::IDLE) {
                _udsScanMode = UdsScanMode::IDLE;
            }
            return;
        }
        LOG_W(TAG, "[UDS NRC] DID=0x%04X -> NRC=0x%02X (%s)",
              _udsPendingDid,
              nrc,
              (nrc == 0x33) ? "SecurityLocked" : "Other");
    }
}

void CanGateway::recordUdsHit(uint16_t did, const uint8_t *data, uint8_t len) {
    if (data == nullptr || _udsSavedCount >= kMaxSavedUdsHits) {
        return;
    }
    for (size_t i = 0; i < _udsSavedCount; i++) {
        if (_udsSavedHits[i].did == did) {
            return;
        }
    }
    UdsHitRecord &rec = _udsSavedHits[_udsSavedCount++];
    rec.did = did;
    rec.len = (len > sizeof(rec.data)) ? static_cast<uint8_t>(sizeof(rec.data)) : len;
    if (rec.len > 0) {
        memcpy(rec.data, data, rec.len);
    }
}

void CanGateway::printUdsHitsSummary() const {
    LOG_I(TAG, "=== TONG HOP UDS MODE 22 HITS (%u) ===", static_cast<unsigned>(_udsSavedCount));
    for (size_t i = 0; i < _udsSavedCount; i++) {
        const UdsHitRecord &rec = _udsSavedHits[i];
        char hexStr[80] = {0};
        size_t off = 0;
        for (uint8_t b = 0; b < rec.len && off < sizeof(hexStr) - 4; b++) {
            off += snprintf(hexStr + off, sizeof(hexStr) - off, "%02X ", rec.data[b]);
        }
        LOG_I(TAG, "  [%2u] DID=0x%04X (%uB) -> [ %s]",
              static_cast<unsigned>(i + 1), rec.did, rec.len, hexStr);
    }
}

void CanGateway::decodeDid0110(const uint8_t *data, uint8_t len) {
    if (data == nullptr || len < 34) {
        return;
    }

    _has0110 = true;
    _hasLiveData = true;

    _liveRpm   = (static_cast<uint16_t>(data[8]) << 8) | data[9];
    _liveTps   = static_cast<uint8_t>((data[10] * 100U) / 255U);
    _liveEct   = static_cast<int16_t>(data[20]) - 40;
    _liveIat   = static_cast<int16_t>(data[24]) - 40;
    _liveMap   = data[26];
    _liveVolt  = data[29] / 10.0f;
    _liveSpeed = data[30];
    _liveInj   = (static_cast<uint16_t>(data[32]) << 8) | data[33];

    _hasIat  = true;
    _hasMap  = true;
    _hasVolt = true;
    _hasInj  = true;

    // Gửi kèm 1 gói TELEMETRY_FAST duy nhất (45B) để Dashboard cập nhật tức thì RPM/Speed/Volt
    // mà không bị mất số liệu nếu 1 frame lẻ trong chuỗi 9 frame ISO-TP bị rớt trên sóng 2.4GHz
    CanPacket fastPkt = {};
    fastPkt.magic = CAN_PACKET_MAGIC;
    fastPkt.type = static_cast<uint8_t>(CanPacketType::TELEMETRY_FAST);
    fastPkt.busState = static_cast<uint8_t>(_can.getState());
    fastPkt.flags = (_activeMode == CanMode::LISTEN_ONLY) ? CAN_FLAG_LISTEN : 0;
    fastPkt.canId = static_cast<uint32_t>(_liveInj);
    fastPkt.dlc = 8;
    fastPkt.data[0] = static_cast<uint8_t>((_liveRpm >> 8) & 0xFF);
    fastPkt.data[1] = static_cast<uint8_t>(_liveRpm & 0xFF);
    fastPkt.data[2] = _liveSpeed;
    fastPkt.data[3] = _liveTps;
    fastPkt.data[4] = static_cast<uint8_t>(_liveEct + 40);
    fastPkt.data[5] = static_cast<uint8_t>(_liveIat + 40);
    fastPkt.data[6] = _liveMap;
    int voltTenths = static_cast<int>(_liveVolt * 10.0f + 0.5f);
    if (voltTenths < 0) voltTenths = 0;
    if (voltTenths > 255) voltTenths = 255;
    fastPkt.data[7] = static_cast<uint8_t>(voltTenths);
    fastPkt.seq = ++_seq;
    fastPkt.timestampMs = millis();
    _espNow.sendPacket(fastPkt);
}

void CanGateway::updateLivePreview(const CanFrame &frame) {
    bool isObd11 = (!frame.extd && frame.id >= 0x7E8 && frame.id <= 0x7EF);
    bool isObd29 = (frame.extd && (frame.id & 0xFFFFFF00UL) == 0x18DAF100UL);
    if ((!isObd11 && !isObd29) || frame.dlc < 4) {
        return;
    }

    // Chỉ phân tích OBD-II trên Single Frame (PCI 0x0x), bỏ qua Consecutive/First Frame của UDS multi-frame
    if ((frame.data[0] & 0xF0) != 0x00) {
        return;
    }

    uint8_t pciLen = frame.data[0] & 0x0F;
    uint8_t service = frame.data[1];
    uint8_t pid = frame.data[2];
    if (service != 0x41 || pciLen < 3) {
        return;
    }

    uint8_t a = frame.data[3];
    uint8_t b = (frame.dlc >= 5) ? frame.data[4] : 0;
    uint8_t c = (frame.dlc >= 6) ? frame.data[5] : 0;
    uint8_t d = (frame.dlc >= 7) ? frame.data[6] : 0;

    switch (pid) {
        case 0x00:
        case 0x20:
        case 0x40:
            if (pciLen >= 6 && frame.dlc >= 7) {
                uint32_t mask = (static_cast<uint32_t>(a) << 24) |
                                (static_cast<uint32_t>(b) << 16) |
                                (static_cast<uint32_t>(c) << 8)  |
                                static_cast<uint32_t>(d);
                char pidList[96] = {0};
                size_t off = 0;
                for (uint8_t bit = 0; bit < 32; bit++) {
                    if (mask & (1UL << (31 - bit))) {
                        uint8_t supPid = pid + bit + 1;
                        if (off < sizeof(pidList) - 5) {
                            off += snprintf(pidList + off, sizeof(pidList) - off, "%02X ", supPid);
                        }
                    }
                }
                LOG_I(TAG, "[ECU Supported PIDs +0x%02X] -> %s", pid, pidList[0] ? pidList : "(none)");
            }
            break;

        case 0x0C:
            if (pciLen >= 4 && frame.dlc >= 5) {
                _liveRpm = static_cast<uint16_t>(((a * 256U) + b) / 4U);
                _hasLiveData = true;
            }
            break;

        case 0x0D:
            _liveSpeed = a;
            _hasLiveData = true;
            break;

        case 0x11:
            _liveTps = static_cast<uint8_t>((a * 100U) / 255U);
            _hasLiveData = true;
            break;

        case 0x05:
            _liveEct = static_cast<int16_t>(a) - 40;
            _hasLiveData = true;
            break;

        case 0x0F:
            _liveIat = static_cast<int16_t>(a) - 40;
            _hasIat = true;
            _hasLiveData = true;
            break;

        case 0x0B:
            _liveMap = a;
            _hasMap = true;
            _hasLiveData = true;
            break;

        case 0x42:
            if (pciLen >= 4 && frame.dlc >= 5) {
                _liveVolt = ((a * 256U) + b) / 1000.0f;
                _hasVolt = true;
                _hasLiveData = true;
            }
            break;

        default:
            break;
    }
}

void CanGateway::updateLed(uint32_t now) {
    // Active LOW trên GPIO 8: nháy nhanh khi có traffic CAN trong 150ms gần nhất, nháy nhịp tim khi rảnh
    if (_lastTxActivityMs > 0 && (now - _lastTxActivityMs < 150)) {
        digitalWrite(PIN_LED_STATUS, ((now / 40) % 2 == 0) ? LOW : HIGH);
    } else if (_can.getState() == CanBusState::BUS_OFF || _can.getState() == CanBusState::ERROR) {
        digitalWrite(PIN_LED_STATUS, ((now / 250) % 2 == 0) ? LOW : HIGH);
    } else {
        digitalWrite(PIN_LED_STATUS, (now % 2000 < 40) ? LOW : HIGH);
    }
}

void CanGateway::logDiagnostics(uint32_t now) {
    if (now - _lastDiagLogMs < kDiagLogIntervalMs) {
        return;
    }
    _lastDiagLogMs = now;

    uint32_t fps = _framesSinceLastLog;
    _framesSinceLastLog = 0;

    if (_hasLastFrame && fps > 0) {
        uint32_t fpsPerSec = fps * (1000UL / kDiagLogIntervalMs);
        char hexStr[32] = {0};
        size_t hexOff = 0;
        for (uint8_t i = 0; i < _lastFrame.dlc && i < CAN_MAX_DLC && hexOff < sizeof(hexStr) - 4; i++) {
            hexOff += snprintf(hexStr + hexOff, sizeof(hexStr) - hexOff, "%02X ", _lastFrame.data[i]);
        }
        // Xóa khoảng trắng cuối cho gọn
        if (hexOff > 0 && hexStr[hexOff - 1] == ' ') {
            hexStr[hexOff - 1] = '\0';
        }

        if (_hasLiveData) {
            char extra[72] = {0};
            size_t off = 0;
            if (_hasIat && off < sizeof(extra) - 12) {
                off += snprintf(extra + off, sizeof(extra) - off, " | IAT=%dC", _liveIat);
            }
            if (_hasMap && off < sizeof(extra) - 12) {
                off += snprintf(extra + off, sizeof(extra) - off, " | MAP=%ukPa", _liveMap);
            }
            if (_hasVolt && off < sizeof(extra) - 14) {
                off += snprintf(extra + off, sizeof(extra) - off, " | BAT=%.1fV", _liveVolt);
            }
            if (_hasInj && off < sizeof(extra) - 14) {
                off += snprintf(extra + off, sizeof(extra) - off, " | INJ=%u", _liveInj);
            }

            LOG_I(TAG, "[LIVE %lu fps] RPM=%4u | SPD=%3u km/h | TPS=%2u%% | ECT=%dC%s | %.1fC | NOW=%lu/%lu | RAW %lX [%s]",
                  static_cast<unsigned long>(fpsPerSec),
                  _liveRpm,
                  _liveSpeed,
                  _liveTps,
                  _liveEct,
                  extra,
                  temperatureRead(),
                  static_cast<unsigned long>(_espNow.getPacketsSent()),
                  static_cast<unsigned long>(_espNow.getPacketsFailed()),
                  static_cast<unsigned long>(_lastFrame.id),
                  hexStr);
        } else {
            LOG_I(TAG, "[CAN->NOW Ch%u] %lu fps | CPU=%luMHz %.1fC | %lu kbps | Last ID=0x%03lX [%s] DLC=%u [%s]",
                  static_cast<unsigned>(_espNow.getChannel()),
                  static_cast<unsigned long>(fpsPerSec),
                  static_cast<unsigned long>(getCpuFrequencyMhz()),
                  temperatureRead(),
                  static_cast<unsigned long>(_activeBitrate) / 1000UL,
                  static_cast<unsigned long>(_lastFrame.id),
                  _lastFrame.extd ? "EXT" : "STD",
                  _lastFrame.dlc,
                  hexStr);
        }
    } else {
        static uint32_t s_hbSkip = 0;
        if ((++s_hbSkip % 2) != 0) {
            return; // Khi chưa có dữ liệu mới, log heartbeat mỗi 1 giây
        }
        LOG_I(TAG, "[HEARTBEAT Ch%u] CPU=%luMHz %.1fC | %s | %lu kbps | %s | TX=%lu Fail=%lu TEC=%lu REC=%lu | RX=%lu | NOW TX=%lu Fail=%lu",
              static_cast<unsigned>(_espNow.getChannel()),
              static_cast<unsigned long>(getCpuFrequencyMhz()),
              temperatureRead(),
              HondaCan::stateToString(_can.getState()),
              static_cast<unsigned long>(_activeBitrate) / 1000UL,
              modeToString(_activeMode),
              static_cast<unsigned long>(_can.getTxCount()),
              static_cast<unsigned long>(_can.getTxFailedCount()),
              static_cast<unsigned long>(_can.getTxErrorCounter()),
              static_cast<unsigned long>(_can.getRxErrorCounter()),
              static_cast<unsigned long>(_can.getRxCount()),
              static_cast<unsigned long>(_espNow.getPacketsSent()),
              static_cast<unsigned long>(_espNow.getPacketsFailed()));
    }
}

void CanGateway::cycleBitrate() {
    CanBitrate nextRate = CanBitrate::KBPS_500;
    switch (_activeBitrate) {
        case CanBitrate::KBPS_500:  nextRate = CanBitrate::KBPS_250;  break;
        case CanBitrate::KBPS_250:  nextRate = CanBitrate::KBPS_125;  break;
        case CanBitrate::KBPS_125:  nextRate = CanBitrate::KBPS_1000; break;
        case CanBitrate::KBPS_1000: nextRate = CanBitrate::KBPS_500;  break;
    }

    LOG_I(TAG, "BOOT bấm ngắn -> Đổi bitrate sang %lu kbps",
          static_cast<unsigned long>(nextRate) / 1000UL);
    applyCanConfig(nextRate, _activeMode);
    scheduleNvsSave();
}

void CanGateway::toggleMode() {
    CanMode nextMode = (_activeMode == CanMode::LISTEN_ONLY) ? CanMode::NORMAL : CanMode::LISTEN_ONLY;
    LOG_I(TAG, "BOOT nhấn giữ -> Chuyển CAN Mode sang %s", modeToString(nextMode));
    applyCanConfig(_activeBitrate, nextMode);
    scheduleNvsSave();
}

bool CanGateway::applyCanConfig(CanBitrate bitrate, CanMode mode) {
    _activeBitrate = bitrate;
    _activeMode = mode;
    bool ok = _can.begin(_activeBitrate, _activeMode);
    LOG_I(TAG, "Áp dụng cấu hình CAN: %lu bps | Mode=%s -> %s",
          static_cast<unsigned long>(_activeBitrate),
          modeToString(_activeMode),
          ok ? "OK" : "FAIL");
    return ok;
}

bool CanGateway::isValidBitrate(uint32_t rawRate, CanBitrate &outRate) {
    switch (rawRate) {
        case 125000:  outRate = CanBitrate::KBPS_125;  return true;
        case 250000:  outRate = CanBitrate::KBPS_250;  return true;
        case 500000:  outRate = CanBitrate::KBPS_500;  return true;
        case 1000000: outRate = CanBitrate::KBPS_1000; return true;
        default:      return false;
    }
}

const char *CanGateway::modeToString(CanMode mode) {
    return (mode == CanMode::NORMAL) ? "NORMAL" : "LISTEN_ONLY";
}

#endif // ROLE_CAN_READER
