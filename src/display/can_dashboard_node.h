#pragma once

#if defined(ROLE_DISPLAY_NODE)

#include <Arduino.h>
#include <EspHondaCanBus.h>
#include "pin_config.h"
#include "can_decoder.h"
#include "can_oled_dashboard.h"
#include "can_sniffer_tool.h"

#ifndef ESPNOW_CAN_CHANNEL
  #define ESPNOW_CAN_CHANNEL CAN_ESPNOW_DEFAULT_CHANNEL
#endif

/**
 * @brief Node 2 Dashboard: nhận gói CanPacket qua ESP-NOW Channel 2, giải mã & vẽ OLED 0.96".
 */
class CanDashboardNode {
public:
    CanDashboardNode();
    ~CanDashboardNode();

    CanDashboardNode(const CanDashboardNode &) = delete;
    CanDashboardNode &operator=(const CanDashboardNode &) = delete;

    bool begin();
    void end();
    void update();

private:
    static constexpr uint32_t kButtonPollMs = 20;
    static constexpr uint32_t kLongPressMs  = 1200;

    void handleButton(uint32_t now);
    void handleLongPress();
    void handleSerialInput();
    void updateLed(uint32_t now);

    EspNowCanService _espNow;
    CanDecoder _decoder;
    CanOledDashboard _dashboard;
    CanSnifferTool _sniffer;

    bool _initialized;
    uint32_t _lastRxActivityMs;

    uint32_t _lastButtonPollMs;
    bool _btnLastRaw;
    bool _btnPressed;
    bool _btnLongHandled;
    uint32_t _btnPressStartMs;

    char _serialBuf[64];
    size_t _serialLen;
};

#endif // ROLE_DISPLAY_NODE
