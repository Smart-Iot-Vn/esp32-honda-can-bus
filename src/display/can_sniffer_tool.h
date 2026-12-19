#pragma once

#if defined(ROLE_DISPLAY_NODE)

#include <Arduino.h>
#include <EspHondaCanBus.h>
#include "can_decoder.h"
#include "can_oled_dashboard.h"

/**
 * @brief Công cụ phân tích CAN Bus qua Serial Monitor (Log RAW, Filter ID, Watch Diff, OBD-II Poll).
 */
class CanSnifferTool {
public:
    CanSnifferTool();
    ~CanSnifferTool() = default;

    void begin(EspNowCanService *espNow, CanDecoder *decoder, CanOledDashboard *dashboard);
    void update();
    void handlePacket(const CanPacket &packet);
    void handleSerialCommand(const char *cmd);

private:
    static constexpr uint32_t kObdPollIntervalMs = 150;

    void printHelp() const;
    void printStats() const;
    void printTrackedIds() const;
    void sendRawCan(uint32_t id, const uint8_t *data, uint8_t dlc, bool extd);

    EspNowCanService *_espNow;
    CanDecoder *_decoder;
    CanOledDashboard *_dashboard;

    bool _logEnabled;
    bool _filterActive;
    uint32_t _filterId;

    bool _watchActive;
    uint32_t _watchId;
    bool _watchHasBaseline;
    uint8_t _watchLastDlc;
    uint8_t _watchLastData[CAN_MAX_DLC];

    bool _obdPolling;
    uint8_t _obdPidIndex;
    uint32_t _lastObdPollMs;
    uint32_t _txSeq;
};

#endif // ROLE_DISPLAY_NODE
