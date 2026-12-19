#pragma once

#if defined(ROLE_CAN_SIMULATOR)

#include <Arduino.h>
#include <EspHondaCanBus.h>
#include "pin_config.h"
#include "fake_can_ecu.h"

#ifndef ESPNOW_CAN_CHANNEL
  #define ESPNOW_CAN_CHANNEL CAN_ESPNOW_DEFAULT_CHANNEL
#endif

/**
 * @brief Chế độ phát khung tin CAN giả lập qua ESP-NOW.
 */
enum class SimStreamProfile : uint8_t {
    HONDA_UDS  = 0, // Honda SH350i (UDS DID 0x0110 ISO-TP 56B + Aux OBD-II 29-bit)
    OBD2_29BIT = 1, // Chuẩn OBD-II 29-bit (0x18DAF110)
    OBD2_11BIT = 2  // Chuẩn OBD-II 11-bit (0x7E8)
};

/**
 * @brief Node mô phỏng CAN Reader (ESP32-C3 Super Mini) phát CanPacket qua ESP-NOW Channel 2.
 * Hỗ trợ chế độ tiết kiệm điện (Eco) giảm nhiệt cho ESP32-C3 Super Mini.
 */
class CanSimulatorNode {
public:
    CanSimulatorNode();
    ~CanSimulatorNode();

    CanSimulatorNode(const CanSimulatorNode &) = delete;
    CanSimulatorNode &operator=(const CanSimulatorNode &) = delete;

    bool begin();
    void end();
    void update();

    uint32_t getRecommendedLoopDelayMs() const;

private:
    // Chu kỳ chế độ thường (Turbo)
    static constexpr uint32_t kHeartbeatTurboMs    = 500;
    static constexpr uint32_t kDid0110TurboMs      = 150;
    static constexpr uint32_t kIsoTpStepTurboMs    = 3;
    static constexpr uint32_t kAuxTurboMs          = 110;
    static constexpr uint32_t kObdTurboMs          = 35;

    // Chu kỳ chế độ tiết kiệm điện (Eco - mặc định)
    static constexpr uint32_t kHeartbeatEcoMs      = 1000;
    static constexpr uint32_t kDid0110EcoActiveMs  = 180;  // Khi thông số đang thay đổi
    static constexpr uint32_t kDid0110EcoSteadyMs  = 350;  // Khi thông số ổn định
    static constexpr uint32_t kDid0110StoppedMs    = 800;  // Khi tắt máy (Key-ON)
    static constexpr uint32_t kIsoTpStepEcoMs      = 4;
    static constexpr uint32_t kAuxEcoActiveMs      = 180;
    static constexpr uint32_t kAuxEcoSteadyMs      = 350;
    static constexpr uint32_t kObdEcoActiveMs      = 50;
    static constexpr uint32_t kObdEcoSteadyMs      = 100;
    static constexpr uint32_t kObdStoppedMs        = 350;
    static constexpr uint32_t kActiveWindowMs      = 1500;

    static constexpr uint32_t kStatPushIntervalMs  = 1000;
    static constexpr uint32_t kButtonPollMs        = 20;
    static constexpr uint32_t kLongPressMs         = 1500;

    void handleSerialInput();
    void executeCommand(const char *cmd);
    void handleIncomingPacket(const CanPacket &packet);
    void handleButton(uint32_t now);
    void processStream(uint32_t now);
    void startDid0110Burst(uint32_t now);
    void stepDid0110Burst(uint32_t now);
    void emitCanFrame(const CanFrame &frame);
    void updateLed(uint32_t now);
    void pushStatLine(uint32_t now);
    void setEcoMode(bool enabled);
    bool applyTxPowerDbm(uint32_t dbm);
    void markActivity();

    static const char *profileToString(SimStreamProfile profile);

    EspNowCanService _espNow;
    FakeCanEcu       _ecu;
    bool             _initialized;

    SimStreamProfile _profile;
    SimPreset        _standalonePreset;
    bool             _txEnabled;
    bool             _ecoMode;
    bool             _webUiConnected;
    bool             _rawLog;

    // Trạng thái phát ISO-TP multi-frame không chặn
    bool     _isoTpBurstActive;
    uint8_t  _isoTpBuf[FakeCanEcu::kDid0110TotalLen];
    size_t   _isoTpOffset;
    uint8_t  _isoTpSeqNum;
    uint32_t _lastIsoTpStepMs;

    // Bộ đếm thời gian & thống kê
    uint32_t _seq;
    uint32_t _totalFrames;
    uint32_t _framesThisSec;
    uint32_t _lastFps;
    uint32_t _lastHeartbeatMs;
    uint32_t _lastDid0110Ms;
    uint32_t _lastAuxMs;
    uint32_t _lastObdFrameMs;
    uint32_t _lastStatMs;
    uint32_t _lastTxActivityMs;
    uint32_t _lastParamChangeMs;
    uint8_t  _auxStep;
    uint8_t  _obdStep;

    // Nút BOOT GPIO 9 (debounce non-blocking)
    uint32_t _lastButtonPollMs;
    bool     _btnLastRaw;
    bool     _btnPressed;
    bool     _btnLongHandled;
    uint32_t _btnPressStartMs;

    // Bộ đệm Serial (fixed array, không dùng heap động)
    char     _serialBuf[96];
    size_t   _serialLen;
};

#endif // ROLE_CAN_SIMULATOR
