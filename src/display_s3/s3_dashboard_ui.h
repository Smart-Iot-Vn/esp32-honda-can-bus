#pragma once

#if defined(ROLE_DISPLAY_S3)

#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include "pin_config.h"
#include "can_decoder.h"
#include "s3_gps_service.h"
#include "s3_map_service.h"
#include "s3_map_wifi_sync.h"

enum class S3ScreenMode : uint8_t {
    DASHBOARD = 0, // 1/4: Táp-lô chính
    MAP_GPS   = 1, // 2/4: Bản đồ số Slippy Map & GPS
    FAULTS    = 2, // 3/4: Thông tin lỗi DTC, Freeze Frame & Link
    DEBUG     = 3  // 4/4: Debug Raw Bytes IN/OUT & Full giá trị đơn giản
};

enum class S3TouchAction : uint8_t {
    NONE = 0,
    CLEAR_DTC_TAP,
    FREEZE_FRAME_TAP,
    INFO_MODAL_TAP,
    CLOSE_MODAL_TAP,
    REFRESH_FREEZE_TAP,
    BRIGHTNESS_TAP,
    DIAG_CARD_TAP,
    MORE_MODE_TAP,
    HOME_MODE_TAP,
    MAP_ZOOM_IN_TAP,
    MAP_ZOOM_OUT_TAP,
    MAP_PROVIDER_TAP,
    MAP_CITY_MODAL_TAP,
    MAP_CITY_SELECT_TAP,
    MAP_FOLLOW_GPS_TAP,
    MAP_RECENTER_TAP,
    MAP_CLEAR_TRACK_TAP,
    MAP_WIFI_SYNC_TAP,
    FAULT_READ_DTC_TAP,
    DEBUG_PAUSE_TAP,
    DEBUG_CLEAR_TAP,
    DEBUG_PING_TAP
};

enum class S3ModalMode : uint8_t {
    NONE = 0,
    FREEZE_FRAME = 1,
    SYSTEM_INFO = 2,
    CITY_PICKER = 3
};

struct S3RawLogEntry {
    uint32_t id;
    uint8_t  dlc;
    uint8_t  data[CAN_MAX_DLC];
    bool     extd;
    bool     isOut;
    uint32_t timestampMs;
    uint16_t count;
};

struct S3DebugViewData {
    const S3RawLogEntry *entries;
    size_t               entryCount;
    uint32_t             totalIn;
    uint32_t             totalOut;
    bool                 paused;
};

/**
 * @brief Giao diện Táp-lô TFT 480x320 hỗ trợ 4 chế độ (Dashboard, Bản đồ số GPS, Thông tin lỗi, Debug Raw).
 */
class S3DashboardUI {
public:
    static constexpr uint8_t kModeCount = 4;

    S3DashboardUI();
    ~S3DashboardUI() = default;

    void begin(Arduino_Canvas *canvas);
    void startBootSweep();
    bool isBootSweepActive() const { return _sweepActive; }

    void setScreenMode(S3ScreenMode mode);
    void cycleScreenMode();
    S3ScreenMode getScreenMode() const { return _screenMode; }

    void render(const CanDashboardModel &model,
                const S3GpsService &gps,
                S3MapService &mapService,
                const S3MapWifiSync &wifiSync,
                const S3DebugViewData &debugData,
                bool espNowConnected,
                uint8_t espNowChannel,
                uint32_t lastEspNowRxMs);

    void setClearConfirmActive(bool active) { _clearConfirmActive = active; }
    bool isClearConfirmActive() const { return _clearConfirmActive; }

    void setModalMode(S3ModalMode mode) { _modalMode = mode; }
    S3ModalMode getModalMode() const { return _modalMode; }
    bool isModalOpen() const { return _modalMode != S3ModalMode::NONE; }

    void setFreezeModalOpen(bool open) { _modalMode = open ? S3ModalMode::FREEZE_FRAME : S3ModalMode::NONE; }
    bool isFreezeModalOpen() const { return _modalMode != S3ModalMode::NONE; }

    void cycleDtcSelection(uint8_t dtcCount);
    void showToast(const char *msg, uint32_t durationMs = 1300);

    S3TouchAction hitTest(int16_t x, int16_t y) const;
    int hitTestCityIndex(int16_t x, int16_t y) const;
    bool isMapViewportPoint(int16_t x, int16_t y) const;

    static const char *lookupDtcDescription(const char *code);
    static const char *modeShortName(S3ScreenMode mode);

private:
    void drawArcSafe(int16_t cx, int16_t cy, int16_t rOuter, int16_t rInner,
                     float startDeg, float endDeg, uint16_t color);
    void drawChamferBox(int16_t x, int16_t y, int16_t w, int16_t h,
                        int16_t cutTopLeft, int16_t cutTopRight,
                        int16_t cutBotLeft, int16_t cutBotRight,
                        uint16_t fillCol, uint16_t borderCol);

    // Vector Icons
    void drawIconSignal(int16_t x, int16_t y, bool active, bool pulse);
    void drawIconGps(int16_t x, int16_t y, uint16_t color);
    void drawIconTurnArrow(int16_t x, int16_t y, bool isRight, uint16_t color);
    void drawIconHeadlight(int16_t x, int16_t y, uint16_t color);
    void drawIconEngine(int16_t x, int16_t y, uint16_t color);
    void drawIconMiniGauge(int16_t x, int16_t y, uint16_t color);
    void drawIconThrottle(int16_t x, int16_t y, uint16_t color);
    void drawIconTemp(int16_t x, int16_t y, uint16_t color);
    void drawIconBattery(int16_t x, int16_t y, uint16_t color);
    void drawIconInjector(int16_t x, int16_t y, uint16_t color);
    void drawIconSpark(int16_t x, int16_t y, uint16_t color);
    void drawIconSliders(int16_t x, int16_t y, uint16_t color);
    void drawIconO2(int16_t x, int16_t y, uint16_t color);
    void drawIconFuel(int16_t x, int16_t y, uint16_t color);
    void drawIconMoto(int16_t x, int16_t y, uint16_t color);
    void drawIconCheckEngine(int16_t x, int16_t y, uint16_t color);
    void drawIconWarning(int16_t x, int16_t y, uint16_t color);
    void drawIconSun(int16_t x, int16_t y, uint16_t color);
    void drawIconTrash(int16_t x, int16_t y, uint16_t color);
    void drawIconDoc(int16_t x, int16_t y, uint16_t color);
    void drawIconInfo(int16_t x, int16_t y, uint16_t color);
    void drawIconGrid(int16_t x, int16_t y, uint16_t color);

    // Thanh trên cùng dùng chung cho cả 4 chế độ
    void drawTopTelltaleBar(const CanDashboardModel &model, const S3GpsData &gps,
                            bool espNowConnected, uint8_t espNowChannel, bool blink);

    // Chế độ 1: Dashboard
    void drawLeftWing(const CanDashboardModel &model, bool offline);
    void drawCenterArch(const CanDashboardModel &model, bool espNowConnected,
                        uint8_t espNowChannel, uint32_t lastEspNowRxMs, bool blink);
    void drawRightWing(const CanDashboardModel &model, bool offline);
    void drawSensorStrip(const CanDashboardModel &model, bool offline);
    void drawDashboardBottomStrip(const CanDashboardModel &model, bool blink);

    // Chế độ 2: Bản đồ Slippy Map & GPS
    void drawMapTilesAndRoute(const S3GpsService &gps, S3MapService &mapService,
                              const S3MapWifiSync &wifiSync, bool blink);
    void drawMapControlPanel(const CanDashboardModel &model, const S3GpsData &gps,
                             const S3MapService &mapService, bool offline);

    // Chế độ 3: Thông tin lỗi & Chẩn đoán
    void drawFaultsScreen(const CanDashboardModel &model, bool espNowConnected,
                          uint8_t espNowChannel, uint32_t lastEspNowRxMs, bool blink);

    // Chế độ 4: Debug Raw IN/OUT & Full giá trị đơn giản
    void drawDebugScreen(const CanDashboardModel &model, const S3GpsData &gps,
                         const S3DebugViewData &debugData, bool offline);

    // Thanh điều hướng đáy cho chế độ phụ & nút MORE chung
    void drawMoreButton(int16_t x, int16_t y, int16_t w, int16_t h);
    void drawSubPageBottomBar(const S3DebugViewData &debugData, const S3MapWifiSync &wifiSync);

    void drawFreezeModal(const CanDashboardModel &model);
    void drawInfoModal(const CanDashboardModel &model, const S3GpsData &gps,
                       const S3MapService &mapService, bool espNowConnected,
                       uint8_t espNowChannel, uint32_t lastEspNowRxMs);
    void drawCityPickerModal(const S3MapService &mapService);
    void drawToastOverlay();

    Arduino_Canvas *_gfx;
    S3ScreenMode    _screenMode;
    bool            _sweepActive;
    uint32_t        _sweepStartMs;
    bool            _clearConfirmActive;
    S3ModalMode     _modalMode;
    uint8_t         _dtcDisplayIndex;

    char            _toastMsg[36];
    uint32_t        _toastUntilMs;
    uint32_t        _lastBlinkMs;
    bool            _blinkState;
};

#endif // ROLE_DISPLAY_S3
