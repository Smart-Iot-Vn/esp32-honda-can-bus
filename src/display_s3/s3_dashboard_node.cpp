#include "s3_dashboard_node.h"

#if defined(ROLE_DISPLAY_S3)

#include <cstdlib>
#include <cstdio>
#include <cstring>
#include "log.h"
#include "espnow_security_helper.h"

static const char *TAG = "S3Dashboard";
static const char *kNvsNamespace = "s3_dash";
static const char *kNvsKeyRot = "rot";
static const char *kNvsKeyBright = "bright";

static const uint8_t kFreezePids[] = { 0x02, 0x0C, 0x0D, 0x05, 0x11, 0x0B };
static constexpr uint8_t kFreezePidCount = sizeof(kFreezePids) / sizeof(kFreezePids[0]);

S3DashboardNode::S3DashboardNode()
    : _initialized(false),
      _lastRenderMs(0),
      _lastTouchPollMs(0),
      _lastTouchActionMs(0),
      _touchWasPressed(false),
      _mapDragging(false),
      _mapLastDragX(0),
      _mapLastDragY(0),
      _lastMapTapMs(0),
      _lastMapTapX(0),
      _lastMapTapY(0),
      _lastMapCacheRev(0),
      _lastButtonPollMs(0),
      _btnLastRaw(HIGH),
      _btnPressed(false),
      _btnLongHandled(false),
      _btnPressStartMs(0),
      _clearConfirmUntilMs(0),
      _freezeQueryActive(false),
      _freezeQueryStep(0),
      _lastFreezeStepMs(0),
      _savedRotation(1),
      _savedBrightness(230),
      _nvsDirty(false),
      _nvsDirtySinceMs(0),
      _txSeq(0),
      _lastEspNowRxMs(0),
      _lastSummaryLogMs(0),
      _lastDtcClearedShownMs(0),
      _rawLogs{},
      _rawLogCount(0),
      _rawTotalIn(0),
      _rawTotalOut(0),
      _debugPaused(false),
      _serialBuf{0},
      _serialLen(0) {
}

S3DashboardNode::~S3DashboardNode() {
    end();
}

void S3DashboardNode::loadSettingsFromNvs() {
    if (!_prefs.begin(kNvsNamespace, true)) {
        _savedRotation = 1;
        _savedBrightness = 230;
        return;
    }
    uint8_t rot = _prefs.getUChar(kNvsKeyRot, 1);
    uint8_t bright = _prefs.getUChar(kNvsKeyBright, 230);
    _prefs.end();

    _savedRotation = (rot == 3) ? 3 : 1;
    _savedBrightness = (bright < 30) ? 230 : bright;
}

void S3DashboardNode::scheduleNvsSave() {
    _nvsDirty = true;
    _nvsDirtySinceMs = millis();
}

void S3DashboardNode::processNvsSave(uint32_t now) {
    if (!_nvsDirty || (now - _nvsDirtySinceMs < kNvsDebounceMs)) {
        return;
    }
    _nvsDirty = false;

    uint8_t curRot = _display.getRotation();
    uint8_t curBright = _display.getBrightness();
    if (curRot == _savedRotation && curBright == _savedBrightness) {
        return;
    }

    if (_prefs.begin(kNvsNamespace, false)) {
        if (curRot != _savedRotation) {
            _prefs.putUChar(kNvsKeyRot, curRot);
            _savedRotation = curRot;
        }
        if (curBright != _savedBrightness) {
            _prefs.putUChar(kNvsKeyBright, curBright);
            _savedBrightness = curBright;
        }
        _prefs.end();
        LOG_I(TAG, "Da luu NVS: rot=%u, bright=%u",
              static_cast<unsigned>(_savedRotation),
              static_cast<unsigned>(_savedBrightness));
    }
}

void S3DashboardNode::appendRawLog(bool isOut, uint32_t id, bool extd, uint8_t dlc,
                                   const uint8_t *data, uint32_t now) {
    if (isOut) {
        _rawTotalOut++;
    } else {
        _rawTotalIn++;
    }

    if (_debugPaused) {
        return;
    }

    uint8_t safeDlc = (dlc > CAN_MAX_DLC) ? CAN_MAX_DLC : dlc;
    if (_rawLogCount > 0) {
        S3RawLogEntry &last = _rawLogs[_rawLogCount - 1U];
        if (last.isOut == isOut &&
            last.id == id &&
            last.extd == extd &&
            last.dlc == safeDlc &&
            (safeDlc == 0 || (data != nullptr && memcmp(last.data, data, safeDlc) == 0))) {
            if (last.count < 9999) {
                last.count++;
            }
            last.timestampMs = now;
            return;
        }
    }

    if (_rawLogCount >= kMaxRawLogs) {
        memmove(&_rawLogs[0], &_rawLogs[1], sizeof(S3RawLogEntry) * (kMaxRawLogs - 1U));
        _rawLogCount = kMaxRawLogs - 1U;
    }

    S3RawLogEntry &entry = _rawLogs[_rawLogCount++];
    entry.id = id;
    entry.dlc = safeDlc;
    memset(entry.data, 0, sizeof(entry.data));
    if (safeDlc > 0 && data != nullptr) {
        memcpy(entry.data, data, safeDlc);
    }
    entry.extd = extd;
    entry.isOut = isOut;
    entry.timestampMs = now;
    entry.count = 1;
}

void S3DashboardNode::showModeToast(S3ScreenMode mode) {
    switch (mode) {
        case S3ScreenMode::DASHBOARD: _ui.showToast("1/4: DASHBOARD", 900); break;
        case S3ScreenMode::MAP_GPS:   _ui.showToast("2/4: BAN DO SO & GPS", 900); break;
        case S3ScreenMode::FAULTS:    _ui.showToast("3/4: THONG TIN LOI", 900); break;
        case S3ScreenMode::DEBUG:     _ui.showToast("4/4: DEBUG RAW IN/OUT", 900); break;
    }
}

void S3DashboardNode::toggleWifiSync() {
    if (_wifiSync.isActive()) {
        _map.setWifiDownloadAllowed(false);
        _wifiSync.stopSync();
        if (!EspNowSecurityHelper::beginSecuredNode(_espNow, CanNodeRole::DISPLAY_S3, ESPNOW_CAN_CHANNEL, WIFI_POWER_11dBm)) {
            LOG_E(TAG, "Khoi phuc ESP-NOW Channel %u that bai!", static_cast<unsigned>(ESPNOW_CAN_CHANNEL));
        }
        _ui.showToast("DA TAT WIFI -> BAT ESP-NOW CH2", 1400);
    } else {
        _espNow.end();
        _wifiSync.startSync();
        if (_wifiSync.getState() == S3WifiSyncState::AP_PORTAL) {
            _ui.showToast("AP: ESP32-S3-MAP-SYNC (192.168.4.1)", 2200);
        } else {
            _ui.showToast("KET NOI WIFI TAI BAN DO...", 1500);
        }
    }
}

bool S3DashboardNode::begin() {
    end();

    pinMode(PIN_BUTTON_BOOT, INPUT_PULLUP);
    // Kéo LOW 3 chân I2S của NS4168 để tránh thả nổi gây tiếng rè đồng bộ với nhịp quét màn hình
    pinMode(PIN_I2S_LRCK, OUTPUT);
    digitalWrite(PIN_I2S_LRCK, LOW);
    pinMode(PIN_I2S_BCLK, OUTPUT);
    digitalWrite(PIN_I2S_BCLK, LOW);
    pinMode(PIN_I2S_DOUT, OUTPUT);
    digitalWrite(PIN_I2S_DOUT, LOW);

    loadSettingsFromNvs();

    _display.setBrightness(_savedBrightness);
    if (!_display.begin(_savedRotation)) {
        LOG_E(TAG, "Khoi tao man hinh ESP32-S3 480x320 that bai!");
    } else {
        _ui.begin(_display.getCanvas());
    }

    _gps.begin(PIN_GPS_RX, PIN_GPS_TX, GPS_UART_BAUD);
    _map.begin();
    _wifiSync.begin();
    _lastMapCacheRev = _map.getCacheRevision();

    if (!EspNowSecurityHelper::beginSecuredNode(_espNow, CanNodeRole::DISPLAY_S3, ESPNOW_CAN_CHANNEL, WIFI_POWER_11dBm)) {
        LOG_E(TAG, "Khoi tao ESP-NOW Channel %u that bai!", static_cast<unsigned>(ESPNOW_CAN_CHANNEL));
    } else {
        LOG_I(TAG, "ESP-NOW Receiver san sang tren Channel %u (Sec=%s).",
              static_cast<unsigned>(_espNow.getChannel()),
              _espNow.isSecurityEnabled() ? "ON" : "OFF");
    }

    _espNow.onPacket([this](const CanPacket &packet) {
        uint32_t rxNow = millis();
        _lastEspNowRxMs = rxNow;
        _decoder.processPacket(packet, _espNow.getPacketsDropped());

        if (packet.type == static_cast<uint8_t>(CanPacketType::RAW_CAN_FRAME)) {
            bool extd = (packet.flags & CAN_FLAG_EXTD) != 0;
            appendRawLog(false, packet.canId, extd, packet.dlc, packet.data, rxNow);
        } else if (packet.type == static_cast<uint8_t>(CanPacketType::CMD_ACK)) {
            LOG_I(TAG, "[CMD_ACK] ID=0x%lX -> %s",
                  static_cast<unsigned long>(packet.canId),
                  (packet.dlc > 0) ? "TX OK" : "TX FAIL");
        }
    });

    _initialized = true;
    LOG_I(TAG, "S3 Dashboard 480x320 san sang! Go 'help' de xem lenh Serial.");
    return true;
}

void S3DashboardNode::end() {
    if (_initialized) {
        _wifiSync.end();
        _espNow.end();
        _map.end();
        _gps.end();
        _display.end();
        _initialized = false;
    }
}

void S3DashboardNode::update() {
    if (!_initialized) {
        return;
    }

    uint32_t now = millis();

    // 1. ESP-NOW RX hoặc WiFi Sync + GPS NMEA + Map engine
    if (!_wifiSync.isActive()) {
        _espNow.update();
    }
    now = millis();
    _wifiSync.update(now);
    _map.setWifiDownloadAllowed(_wifiSync.isConnected());

    _gps.update(now);
    _map.update(now, _gps.getData());

    // 2. Cập nhật bộ đếm FPS, timeout tốc độ/RPM & thời gian chạy
    _decoder.update(now);

    const CanDashboardModel &model = _decoder.getModel();
    if (model.dtcClearedAtMs > 0 && model.dtcClearedAtMs != _lastDtcClearedShownMs) {
        _lastDtcClearedShownMs = model.dtcClearedAtMs;
        _ui.showToast("ECU DA XOA MA LOI!", 1600);
    }

    // 3. Hết hạn xác nhận Xóa lỗi sau 3.5s
    if (_ui.isClearConfirmActive() && static_cast<int32_t>(now - _clearConfirmUntilMs) >= 0) {
        _ui.setClearConfirmActive(false);
    }

    // 4. Máy trạng thái hỏi Freeze Frame (non-blocking)
    processFreezeFrameQuery(now);

    // 5. Đọc cảm ứng, nút BOOT, lệnh Serial & NVS debounce
    handleTouch(now);
    handleButton(now);
    handleSerialInput();
    processNvsSave(now);

    // Làm mới ngay nếu có tile mới tải xong vào SD/RAM
    uint32_t curRev = _map.getCacheRevision();
    if (curRev != _lastMapCacheRev) {
        _lastMapCacheRev = curRev;
        _lastRenderMs = 0;
    }

    // 6. Render 4 chế độ HUD 480x320 trên PSRAM Canvas
    uint32_t renderPeriod = _ui.isBootSweepActive() ? kSweepRenderMs : kRenderIntervalMs;
    if (_display.isInitialized() && (_lastRenderMs == 0 || (now - _lastRenderMs >= renderPeriod))) {
        _lastRenderMs = now;
        bool connected = !_wifiSync.isActive() && _espNow.isConnected(2500);
        S3DebugViewData debugData = {
            _rawLogs,
            _rawLogCount,
            _rawTotalIn,
            _rawTotalOut,
            _debugPaused
        };
        _ui.render(model, _gps, _map, _wifiSync, debugData, connected,
                   _espNow.getChannel(), _lastEspNowRxMs);
        _display.flush();
    }

    // 7. Log tóm tắt qua USB Serial (CAN 1Hz khi có bus, GPS mỗi 3s để dễ theo dõi kết nối GPS)
    if (now - _lastSummaryLogMs >= 1000) {
        _lastSummaryLogMs = now;
        const S3GpsData &gd = _gps.getData();
        static uint8_t s_gpsLogTick = 0;
        if (model.hasDecodedTelemetry && model.telemetry.busConnected) {
            LOG_I(TAG, "[LIVE %lufps] RPM=%4u | SPD=%3u | TPS=%2u%% | ECT=%dC | BAT=%.1fV | DTC=%u | GPS=%s(u%u/v%u/%udB)",
                  static_cast<unsigned long>(model.fps),
                  static_cast<unsigned>(model.telemetry.rpm),
                  static_cast<unsigned>(model.telemetry.speed),
                  static_cast<unsigned>(model.telemetry.tps),
                  model.telemetry.ect,
                  model.telemetry.batteryVolt,
                  static_cast<unsigned>(model.dtcCount),
                  gd.hasFix ? "FIX" : (gd.connected ? "NOFX" : "OFF"),
                  static_cast<unsigned>(gd.satellites),
                  static_cast<unsigned>(gd.satellitesInView),
                  static_cast<unsigned>(gd.maxSnr));
        } else if ((++s_gpsLogTick % 3U) == 0) {
            const char *modeStr = (gd.fixMode == 3) ? "3D" : (gd.fixMode == 2) ? "2D" : (gd.fixMode == 1) ? "NO" : "--";
            LOG_I(TAG, "[GPS] %s | Port=RX:%d TX:%d @%lu | Bytes=%lu | NMEA=%lu (Err=%lu) | Sat=u%u/v%u SNR=%udB %s | Fix=%s | UTC=%02u:%02u:%02u%s",
                  gd.connected ? "CONNECTED" : "WAITING",
                  gd.activeRxPin,
                  gd.activeTxPin,
                  static_cast<unsigned long>(gd.activeBaud),
                  static_cast<unsigned long>(gd.rxBytes),
                  static_cast<unsigned long>(gd.rxSentences),
                  static_cast<unsigned long>(gd.badChecksumCount),
                  static_cast<unsigned>(gd.satellites),
                  static_cast<unsigned>(gd.satellitesInView),
                  static_cast<unsigned>(gd.maxSnr),
                  modeStr,
                  gd.hasFix ? "YES" : "NO",
                  static_cast<unsigned>(gd.utcHour),
                  static_cast<unsigned>(gd.utcMin),
                  static_cast<unsigned>(gd.utcSec),
                  gd.hasTime ? "" : "(--)");
        }
    }
}

void S3DashboardNode::handleTouch(uint32_t now) {
    if (!_display.isTouchInitialized() || (now - _lastTouchPollMs < kTouchPollMs)) {
        return;
    }
    _lastTouchPollMs = now;

    S3TouchPoint pt = _display.readTouch();
    if (!pt.touched) {
        _touchWasPressed = false;
        _mapDragging = false;
        return;
    }

    // Kéo rê & Double-Tap trực tiếp trên vùng bản đồ Slippy Map
    if (_ui.isMapViewportPoint(pt.x, pt.y)) {
        if (!_touchWasPressed) {
            int32_t dxTap = pt.x - _lastMapTapX;
            int32_t dyTap = pt.y - _lastMapTapY;
            if ((now - _lastMapTapMs < kDoubleTapMs) && (dxTap * dxTap + dyTap * dyTap < 900)) {
                _map.zoomIn();
                _lastMapTapMs = 0;
                _mapDragging = false;
                _touchWasPressed = true;
                _lastRenderMs = 0;
                return;
            }
            _lastMapTapMs = now;
            _lastMapTapX = pt.x;
            _lastMapTapY = pt.y;
            _mapLastDragX = pt.x;
            _mapLastDragY = pt.y;
            _mapDragging = true;
            _touchWasPressed = true;
            return;
        }

        if (_mapDragging) {
            int16_t dx = pt.x - _mapLastDragX;
            int16_t dy = pt.y - _mapLastDragY;
            if (abs(dx) >= 2 || abs(dy) >= 2) {
                int32_t cx = 0;
                int32_t cy = 0;
                _map.getCenterPixel(cx, cy);
                _map.setFollowGps(false);
                _map.setCenterPixel(cx - dx, cy - dy);
                _mapLastDragX = pt.x;
                _mapLastDragY = pt.y;
                _lastRenderMs = 0;
            }
        }
        return;
    }

    if (_touchWasPressed || (now - _lastTouchActionMs < kTouchCooldownMs)) {
        return;
    }
    _touchWasPressed = true;
    _lastTouchActionMs = now;

    S3TouchAction action = _ui.hitTest(pt.x, pt.y);
    switch (action) {
        case S3TouchAction::MORE_MODE_TAP:
            _ui.cycleScreenMode();
            showModeToast(_ui.getScreenMode());
            break;

        case S3TouchAction::HOME_MODE_TAP:
            _ui.setScreenMode(S3ScreenMode::DASHBOARD);
            showModeToast(S3ScreenMode::DASHBOARD);
            break;

        case S3TouchAction::MAP_ZOOM_IN_TAP:
            _map.zoomIn();
            _lastRenderMs = 0;
            break;

        case S3TouchAction::MAP_ZOOM_OUT_TAP:
            _map.zoomOut();
            _lastRenderMs = 0;
            break;

        case S3TouchAction::MAP_PROVIDER_TAP:
            _map.switchProvider();
            _ui.showToast(_map.getProviderName(), 1100);
            _lastRenderMs = 0;
            break;

        case S3TouchAction::MAP_CITY_MODAL_TAP:
            _ui.setModalMode(S3ModalMode::CITY_PICKER);
            break;

        case S3TouchAction::MAP_CITY_SELECT_TAP: {
            int cityIdx = _ui.hitTestCityIndex(pt.x, pt.y);
            if (cityIdx >= 0) {
                _map.moveToCity(static_cast<size_t>(cityIdx));
                const S3MapCity *c = S3MapService::getCity(static_cast<size_t>(cityIdx));
                _ui.setModalMode(S3ModalMode::NONE);
                if (c != nullptr) {
                    _ui.showToast(c->name, 1000);
                }
                _lastRenderMs = 0;
            }
            break;
        }

        case S3TouchAction::MAP_FOLLOW_GPS_TAP:
            _map.setFollowGps(!_map.isFollowGps());
            _ui.showToast(_map.isFollowGps() ? "GPS: BAM DUONG" : "GPS: TU DO", 900);
            break;

        case S3TouchAction::MAP_RECENTER_TAP:
            if (_gps.getData().hasFix) {
                _map.setFollowGps(true);
                _map.setCenter(_gps.getData().latitude, _gps.getData().longitude);
                _ui.showToast("TAM VE VI TRI GPS", 900);
            } else {
                _map.moveToCity(_map.getCurrentCityIndex());
                _ui.showToast("TAM VE TINH DA CHON", 900);
            }
            _lastRenderMs = 0;
            break;

        case S3TouchAction::MAP_CLEAR_TRACK_TAP:
            _gps.clearTrack();
            _ui.showToast("DA XOA VET QUY DAO GPS", 1100);
            break;

        case S3TouchAction::MAP_WIFI_SYNC_TAP:
            toggleWifiSync();
            break;

        case S3TouchAction::FAULT_READ_DTC_TAP:
            triggerReadDtcs();
            _ui.showToast("DANG QUET MA LOI DTC...", 1000);
            break;

        case S3TouchAction::DEBUG_PAUSE_TAP:
            _debugPaused = !_debugPaused;
            _ui.showToast(_debugPaused ? "DEBUG: PAUSED" : "DEBUG: LIVE", 900);
            break;

        case S3TouchAction::DEBUG_CLEAR_TAP:
            _rawLogCount = 0;
            _rawTotalIn = 0;
            _rawTotalOut = 0;
            _ui.showToast("DA XOA RAW LOG", 900);
            break;

        case S3TouchAction::DEBUG_PING_TAP:
            triggerReadDtcs();
            _ui.showToast("DA GUI PING MODE 03", 900);
            break;

        case S3TouchAction::CLEAR_DTC_TAP:
            if (!_ui.isClearConfirmActive()) {
                _ui.setClearConfirmActive(true);
                _clearConfirmUntilMs = now + kClearConfirmMs;
                _ui.showToast("CHAM LAN NUA DE XAC NHAN XOA LOI", 1800);
            } else {
                _ui.setClearConfirmActive(false);
                triggerClearDtcs();
            }
            break;

        case S3TouchAction::FREEZE_FRAME_TAP:
            _ui.setModalMode(S3ModalMode::FREEZE_FRAME);
            startFreezeFrameQuery();
            break;

        case S3TouchAction::INFO_MODAL_TAP:
            _ui.setModalMode(S3ModalMode::SYSTEM_INFO);
            break;

        case S3TouchAction::REFRESH_FREEZE_TAP:
            startFreezeFrameQuery();
            _ui.showToast("READING FREEZE...", 900);
            break;

        case S3TouchAction::CLOSE_MODAL_TAP:
            _ui.setModalMode(S3ModalMode::NONE);
            break;

        case S3TouchAction::DIAG_CARD_TAP:
            if (_decoder.getModel().dtcCount > 1) {
                _ui.cycleDtcSelection(_decoder.getModel().dtcCount);
            } else {
                _ui.setScreenMode(S3ScreenMode::FAULTS);
                triggerReadDtcs();
                _ui.showToast("3/4: THONG TIN LOI", 1000);
            }
            break;

        case S3TouchAction::BRIGHTNESS_TAP: {
            _display.cycleBrightness();
            scheduleNvsSave();
            char msg[28];
            snprintf(msg, sizeof(msg), "DO SANG: %u%%",
                     static_cast<unsigned>((_display.getBrightness() * 100U) / 255U));
            _ui.showToast(msg, 1000);
            break;
        }

        default:
            break;
    }
}

void S3DashboardNode::handleButton(uint32_t now) {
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
        _display.flipRotation();
        scheduleNvsSave();
        _ui.showToast("DA DAO CHIEU MAN HINH 180", 1200);
    }

    if (_btnPressed && raw) {
        if (!_btnLongHandled && (now - _btnPressStartMs >= kButtonPollMs)) {
            if (_ui.isModalOpen()) {
                _ui.setModalMode(S3ModalMode::NONE);
            } else {
                _ui.cycleScreenMode();
                showModeToast(_ui.getScreenMode());
            }
        }
        _btnPressed = false;
    }

    _btnLastRaw = raw;
}

void S3DashboardNode::handleSerialInput() {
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

void S3DashboardNode::executeSerialCommand(const char *cmd) {
    if (cmd == nullptr || cmd[0] == '\0') {
        return;
    }

    if (EspNowSecurityHelper::handleSerialCommand(_espNow, cmd)) {
        return;
    }

    if (strcmp(cmd, "help") == 0) {
        LOG_I(TAG, "=== LENH S3 DASHBOARD ===");
        LOG_I(TAG, "  stat | mac | secstat | peer add/del/list/clear");
        LOG_I(TAG, "  more             : Chuyen vong 4 che do man hinh");
        LOG_I(TAG, "  mode 1..4        : Chon che do (1:HUD, 2:MAP, 3:DTC, 4:DBG)");
        LOG_I(TAG, "  city <0..15>     : Chuyen tam ban do toi tinh/thanh pho");
        LOG_I(TAG, "  zoom <4..18>     : Dat muc zoom ban do");
        LOG_I(TAG, "  wifi <ssid> <pw> : Luu WiFi NVS cho che do Sync Map");
        LOG_I(TAG, "  sync             : Bat/tat che do WiFi Sync Map");
        LOG_I(TAG, "  gps [raw on|off] : Xem chi tiet GPS NMEA / bat tat dump raw");
        LOG_I(TAG, "  dtc / clear_dtc  : Doc / xoa ma loi DTC");
        LOG_I(TAG, "  freeze           : Doc Freeze Frame Mode 02");
        LOG_I(TAG, "  rot / bright     : Dao chieu 180 / doi do sang");
        LOG_I(TAG, "  reset_trip       : Reset Peak / Trip / GPS Track");
    } else if (strcmp(cmd, "stat") == 0) {
        const CanDashboardModel &m = _decoder.getModel();
        const S3GpsData &gd = _gps.getData();
        LOG_I(TAG, "[STAT] Mode=%u/4 | Ch%u | Reader=%s | FPS=%lu | GPS=%s(%u) | SD=%s Z=%d (%s) | WiFi=%s",
              static_cast<unsigned>(static_cast<uint8_t>(_ui.getScreenMode()) + 1U),
              static_cast<unsigned>(_espNow.getChannel()),
              HondaCan::stateToString(m.readerBusState),
              static_cast<unsigned long>(m.fps),
              gd.hasFix ? "FIX" : (gd.connected ? "NOFX" : "OFF"),
              static_cast<unsigned>(gd.satellites),
              _map.isSdMounted() ? "OK" : "NO",
              _map.getZoom(),
              _map.getProviderShortName(),
              _wifiSync.getStateText());
    } else if (strcmp(cmd, "more") == 0) {
        _ui.cycleScreenMode();
        showModeToast(_ui.getScreenMode());
    } else if (strncmp(cmd, "mode ", 5) == 0) {
        int m = cmd[5] - '1';
        if (m >= 0 && m < S3DashboardUI::kModeCount) {
            _ui.setScreenMode(static_cast<S3ScreenMode>(m));
            showModeToast(_ui.getScreenMode());
        } else {
            LOG_W(TAG, "Dung 'mode 1' den 'mode 4'.");
        }
    } else if (strncmp(cmd, "city ", 5) == 0) {
        int idx = atoi(cmd + 5);
        if (idx >= 0 && static_cast<size_t>(idx) < S3MapService::getCityCount()) {
            _map.moveToCity(static_cast<size_t>(idx));
            const S3MapCity *c = S3MapService::getCity(static_cast<size_t>(idx));
            if (c != nullptr) {
                LOG_I(TAG, "Da chuyen ban do toi %s (%.4f, %.4f)", c->name, c->lat, c->lon);
            }
        }
    } else if (strncmp(cmd, "zoom ", 5) == 0) {
        int z = atoi(cmd + 5);
        _map.setZoom(z);
        LOG_I(TAG, "Map Zoom = %d", _map.getZoom());
    } else if (strncmp(cmd, "wifi ", 5) == 0) {
        const char *args = cmd + 5;
        const char *space = strchr(args, ' ');
        char ssidBuf[33] = {0};
        char passBuf[65] = {0};
        if (space != nullptr) {
            size_t sLen = static_cast<size_t>(space - args);
            if (sLen >= sizeof(ssidBuf)) sLen = sizeof(ssidBuf) - 1;
            memcpy(ssidBuf, args, sLen);
            strncpy(passBuf, space + 1, sizeof(passBuf) - 1);
        } else {
            strncpy(ssidBuf, args, sizeof(ssidBuf) - 1);
        }
        if (_wifiSync.saveCredentials(ssidBuf, passBuf)) {
            LOG_I(TAG, "Da luu WiFi '%s'. Go 'sync' hoac bam WIFI SYNC tren man hinh.", ssidBuf);
        }
    } else if (strcmp(cmd, "sync") == 0) {
        toggleWifiSync();
    } else if (strcmp(cmd, "gps raw") == 0) {
        bool next = !_gps.isRawLogEnabled();
        _gps.setRawLogEnabled(next);
        LOG_I(TAG, "[GPS] Raw NMEA dump = %s", next ? "ON" : "OFF");
    } else if (strcmp(cmd, "gps raw on") == 0) {
        _gps.setRawLogEnabled(true);
        LOG_I(TAG, "[GPS] Raw NMEA dump = ON");
    } else if (strcmp(cmd, "gps raw off") == 0) {
        _gps.setRawLogEnabled(false);
        LOG_I(TAG, "[GPS] Raw NMEA dump = OFF");
    } else if (strcmp(cmd, "gps") == 0) {
        const S3GpsData &gd = _gps.getData();
        const char *modeStr = (gd.fixMode == 3) ? "3D" : (gd.fixMode == 2) ? "2D" : (gd.fixMode == 1) ? "NO_FIX" : "UNKNOWN";
        LOG_I(TAG, "[GPS] Conn=%d Fix=%d (%s) Lock=%d Port=RX:%d/TX:%d@%lu Raw=%s",
              gd.connected ? 1 : 0, gd.hasFix ? 1 : 0, modeStr,
              gd.portLocked ? 1 : 0,
              gd.activeRxPin, gd.activeTxPin, static_cast<unsigned long>(gd.activeBaud),
              _gps.isRawLogEnabled() ? "ON" : "OFF");
        LOG_I(TAG, "[GPS] Bytes=%lu NMEA=%lu BadChk=%lu (RMC=%lu GGA=%lu GSV=%lu GSA=%lu)",
              static_cast<unsigned long>(gd.rxBytes),
              static_cast<unsigned long>(gd.rxSentences),
              static_cast<unsigned long>(gd.badChecksumCount),
              static_cast<unsigned long>(gd.rmcCount),
              static_cast<unsigned long>(gd.ggaCount),
              static_cast<unsigned long>(gd.gsvCount),
              static_cast<unsigned long>(gd.gsaCount));
        LOG_I(TAG, "[GPS] SatUsed=%u SatInView=%u MaxSNR=%udB HDOP=%.1f UTC=%02u:%02u:%02u%s",
              static_cast<unsigned>(gd.satellites),
              static_cast<unsigned>(gd.satellitesInView),
              static_cast<unsigned>(gd.maxSnr),
              gd.hdop,
              static_cast<unsigned>(gd.utcHour),
              static_cast<unsigned>(gd.utcMin),
              static_cast<unsigned>(gd.utcSec),
              gd.hasTime ? "" : "(none)");
        LOG_I(TAG, "[GPS] Lat=%.6f Lon=%.6f Spd=%.1fkm/h Alt=%.1fm Pts=%u",
              gd.latitude, gd.longitude, gd.speedKmh, gd.altitudeM,
              static_cast<unsigned>(_gps.getTrackCount()));
        if (_gps.getLastRmc()[0] != '\0') LOG_I(TAG, "[GPS] Last RMC: %s", _gps.getLastRmc());
        if (_gps.getLastGga()[0] != '\0') LOG_I(TAG, "[GPS] Last GGA: %s", _gps.getLastGga());
        if (_gps.getLastGsa()[0] != '\0') LOG_I(TAG, "[GPS] Last GSA: %s", _gps.getLastGsa());
        if (_gps.getLastTxt()[0] != '\0') LOG_I(TAG, "[GPS] Last TXT: %s", _gps.getLastTxt());
    } else if (strcmp(cmd, "dtc") == 0) {
        triggerReadDtcs();
    } else if (strcmp(cmd, "clear_dtc") == 0) {
        triggerClearDtcs();
    } else if (strcmp(cmd, "freeze") == 0) {
        _ui.setModalMode(S3ModalMode::FREEZE_FRAME);
        startFreezeFrameQuery();
    } else if (strcmp(cmd, "rot") == 0) {
        _display.flipRotation();
        scheduleNvsSave();
    } else if (strcmp(cmd, "bright") == 0) {
        _display.cycleBrightness();
        scheduleNvsSave();
    } else if (strcmp(cmd, "sweep") == 0) {
        _ui.startBootSweep();
    } else if (strcmp(cmd, "reset_trip") == 0) {
        _decoder.resetTripStats();
        _gps.clearTrack();
        _ui.showToast("DA RESET PEAK/TRIP/GPS", 1200);
    } else {
        LOG_W(TAG, "Khong ro lenh '%s'. Go 'help' de xem danh sach.", cmd);
    }
}

bool S3DashboardNode::useExtendedObdAddressing() const {
    const CanDashboardModel &m = _decoder.getModel();
    if (m.source == TelemetrySource::UDS_HONDA) {
        return true;
    }
    size_t count = _decoder.getTrackedCount();
    for (size_t i = 0; i < count; i++) {
        const CanIdEntry *e = _decoder.getTrackedEntry(i);
        if (e != nullptr && e->extd) {
            return true;
        }
    }
    return false;
}

void S3DashboardNode::sendCanCommand(uint32_t id, const uint8_t *data, uint8_t dlc, bool extd) {
    if (_wifiSync.isActive()) {
        _ui.showToast("TAT WIFI SYNC DE GUI LENH CAN", 1200);
        return;
    }
    CanPacket pkt = {};
    pkt.magic = CAN_PACKET_MAGIC;
    pkt.type = static_cast<uint8_t>(CanPacketType::SEND_RAW_CAN);
    pkt.flags = extd ? CAN_FLAG_EXTD : 0;
    pkt.canId = id;
    pkt.dlc = (dlc > CAN_MAX_DLC) ? CAN_MAX_DLC : dlc;
    if (pkt.dlc > 0 && data != nullptr) {
        memcpy(pkt.data, data, pkt.dlc);
    }
    pkt.seq = ++_txSeq;
    pkt.timestampMs = millis();

    _espNow.sendPacket(pkt);
    appendRawLog(true, id, extd, pkt.dlc, pkt.data, pkt.timestampMs);
}

void S3DashboardNode::triggerReadDtcs() {
    bool extd = useExtendedObdAddressing();
    uint32_t txId = extd ? 0x18DB33F1UL : 0x7DFUL;
    uint8_t req[CAN_MAX_DLC] = { 0x01, 0x03, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55 };
    sendCanCommand(txId, req, CAN_MAX_DLC, extd);
    LOG_I(TAG, "Gui yeu cau doc DTC (Mode 0x03, ID=0x%lX).", static_cast<unsigned long>(txId));
}

void S3DashboardNode::triggerClearDtcs() {
    bool extd = useExtendedObdAddressing();
    uint32_t txId = extd ? 0x18DB33F1UL : 0x7DFUL;
    uint8_t req[CAN_MAX_DLC] = { 0x01, 0x04, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55 };
    sendCanCommand(txId, req, CAN_MAX_DLC, extd);
    _ui.showToast("DA GUI LENH XOA LOI (04)", 1500);
    LOG_I(TAG, "Gui lenh xoa ma loi DTC (Mode 0x04, ID=0x%lX).", static_cast<unsigned long>(txId));
}

void S3DashboardNode::startFreezeFrameQuery() {
    _freezeQueryActive = true;
    _freezeQueryStep = 0;
    _lastFreezeStepMs = 0;
}

void S3DashboardNode::processFreezeFrameQuery(uint32_t now) {
    if (!_freezeQueryActive) {
        return;
    }
    if (_lastFreezeStepMs > 0 && (now - _lastFreezeStepMs < kFreezeStepMs)) {
        return;
    }
    _lastFreezeStepMs = now;

    if (_freezeQueryStep >= kFreezePidCount) {
        _freezeQueryActive = false;
        return;
    }

    uint8_t pid = kFreezePids[_freezeQueryStep++];
    bool extd = useExtendedObdAddressing();
    uint32_t txId = extd ? 0x18DB33F1UL : 0x7DFUL;
    uint8_t req[CAN_MAX_DLC] = { 0x03, 0x02, pid, 0x00, 0x55, 0x55, 0x55, 0x55 };
    sendCanCommand(txId, req, CAN_MAX_DLC, extd);
}

#endif // ROLE_DISPLAY_S3
