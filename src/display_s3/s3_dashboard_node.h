#pragma once

#if defined(ROLE_DISPLAY_S3)

#include <Arduino.h>
#include <Preferences.h>
#include <EspHondaCanBus.h>
#include "pin_config.h"
#include "can_decoder.h"
#include "s3_display_driver.h"
#include "s3_dashboard_ui.h"
#include "s3_gps_service.h"
#include "s3_map_service.h"
#include "s3_map_wifi_sync.h"

#ifndef ESPNOW_CAN_CHANNEL
  #define ESPNOW_CAN_CHANNEL CAN_ESPNOW_DEFAULT_CHANNEL
#endif

/**
 * @brief Node 3 Dashboard 3.5" 480x320 trên ESP32-S3: nhận CanPacket qua ESP-NOW Ch2, GPS, Bản đồ SD & 4 chế độ HUD.
 */
class S3DashboardNode {
public:
    S3DashboardNode();
    ~S3DashboardNode();

    S3DashboardNode(const S3DashboardNode &) = delete;
    S3DashboardNode &operator=(const S3DashboardNode &) = delete;

    bool begin();
    void end();
    void update();

private:
    static constexpr uint32_t kRenderIntervalMs   = 50;   // ~20 FPS
    static constexpr uint32_t kSweepRenderMs      = 30;   // ~33 FPS khi sweep khởi động
    static constexpr uint32_t kTouchPollMs        = 20;
    static constexpr uint32_t kTouchCooldownMs    = 250;
    static constexpr uint32_t kDoubleTapMs        = 350;
    static constexpr uint32_t kButtonPollMs       = 20;
    static constexpr uint32_t kLongPressMs        = 1200;
    static constexpr uint32_t kClearConfirmMs     = 3500;
    static constexpr uint32_t kFreezeStepMs       = 55;
    static constexpr uint32_t kNvsDebounceMs      = 800;
    static constexpr size_t   kMaxRawLogs         = 16;

    void loadSettingsFromNvs();
    void scheduleNvsSave();
    void processNvsSave(uint32_t now);

    void handleTouch(uint32_t now);
    void handleButton(uint32_t now);
    void handleSerialInput();
    void executeSerialCommand(const char *cmd);

    void toggleWifiSync();
    void triggerReadDtcs();
    void triggerClearDtcs();
    void startFreezeFrameQuery();
    void processFreezeFrameQuery(uint32_t now);
    void sendCanCommand(uint32_t id, const uint8_t *data, uint8_t dlc, bool extd);
    bool useExtendedObdAddressing() const;

    void appendRawLog(bool isOut, uint32_t id, bool extd, uint8_t dlc, const uint8_t *data, uint32_t now);
    void showModeToast(S3ScreenMode mode);

    EspNowCanService _espNow;
    CanDecoder       _decoder;
    S3DisplayDriver  _display;
    S3DashboardUI    _ui;
    S3GpsService     _gps;
    S3MapService     _map;
    S3MapWifiSync    _wifiSync;
    Preferences      _prefs;

    bool     _initialized;
    uint32_t _lastRenderMs;
    uint32_t _lastTouchPollMs;
    uint32_t _lastTouchActionMs;
    bool     _touchWasPressed;

    bool     _mapDragging;
    int16_t  _mapLastDragX;
    int16_t  _mapLastDragY;
    uint32_t _lastMapTapMs;
    int16_t  _lastMapTapX;
    int16_t  _lastMapTapY;
    uint32_t _lastMapCacheRev;

    uint32_t _lastButtonPollMs;
    bool     _btnLastRaw;
    bool     _btnPressed;
    bool     _btnLongHandled;
    uint32_t _btnPressStartMs;

    uint32_t _clearConfirmUntilMs;
    bool     _freezeQueryActive;
    uint8_t  _freezeQueryStep;
    uint32_t _lastFreezeStepMs;

    uint8_t  _savedRotation;
    uint8_t  _savedBrightness;
    bool     _nvsDirty;
    uint32_t _nvsDirtySinceMs;

    uint32_t _txSeq;
    uint32_t _lastEspNowRxMs;
    uint32_t _lastSummaryLogMs;
    uint32_t _lastDtcClearedShownMs;

    S3RawLogEntry _rawLogs[kMaxRawLogs];
    size_t        _rawLogCount;
    uint32_t      _rawTotalIn;
    uint32_t      _rawTotalOut;
    bool          _debugPaused;

    char     _serialBuf[96];
    size_t   _serialLen;
};

#endif // ROLE_DISPLAY_S3
