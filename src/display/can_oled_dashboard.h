#pragma once

#if defined(ROLE_DISPLAY_NODE)

#include <Arduino.h>
#include <U8g2lib.h>
#include <Wire.h>
#include "can_decoder.h"

enum class DashboardPage : uint8_t {
    HUD_MAIN  = 0,
    SENSORS   = 1,
    PEAK_TRIP = 2,
    LIVE_CAN  = 3
};

/**
 * @brief Điều khiển màn hình OLED 0.96" SSD1306 (I2C SDA=21, SCL=22) với 4 trang Dashboard (nhấn BOOT để Show More).
 */
class CanOledDashboard {
public:
    CanOledDashboard(int sdaPin = 21, int sclPin = 22);
    ~CanOledDashboard();

    CanOledDashboard(const CanOledDashboard &) = delete;
    CanOledDashboard &operator=(const CanOledDashboard &) = delete;

    bool begin();
    void end();
    void update(const CanDecoder &decoder, bool espNowConnected, uint8_t espNowChannel);

    void showSplash(const char *title = "CAN DASHBOARD", const char *subtitle = "ESP-NOW CH2");
    void cyclePage();
    void setPage(DashboardPage page);
    DashboardPage getPage() const { return _page; }
    void showToast(const char *message, uint32_t durationMs = 900);

    static const char *pageToString(DashboardPage page);
    static const char *pageShortLabel(DashboardPage page);

private:
    static constexpr uint8_t  kOledI2cAddr      = 0x3C;
    static constexpr uint32_t kRenderIntervalMs = 50;    // ~20 FPS
    static constexpr uint32_t kReinitIntervalMs = 5000;
    static constexpr uint8_t  kPageCount        = 4;

    bool probeI2cOled();
    void drawSignalIcon(int x, int y, bool active, bool pulse);
    void drawHeaderBar(const char *leftText, const char *badgeText, uint32_t fps, bool connected);
    void drawSensorCell(int x, int y, int w, int h, const char *label, const char *value, bool alert = false);
    void drawRpmBar(uint16_t rpm);
    void drawToastOverlay();

    void renderWirelessOffline(uint8_t espNowChannel);
    void renderHudMain(const CanDashboardModel &model);
    void renderSensorsPage(const CanDashboardModel &model);
    void renderPeakTripPage(const CanDashboardModel &model);
    void renderLiveCan(const CanDecoder &decoder, uint8_t espNowChannel);

    int _sdaPin;
    int _sclPin;
    bool _isInitialized;
    DashboardPage _page;
    bool _autoSwitchPending;
    uint32_t _lastRenderMs;
    uint32_t _lastReinitAttemptMs;
    uint32_t _animTick;

    char _toastMsg[28];
    uint32_t _toastUntilMs;

    U8G2_SSD1306_128X64_NONAME_F_HW_I2C *_u8g2;
};

#endif // ROLE_DISPLAY_NODE
