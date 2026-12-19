#pragma once

#if defined(ROLE_CAN_READER)

#include <Arduino.h>
#include <Preferences.h>
#include <EspHondaCanBus.h>
#include "pin_config.h"

#ifndef ESPNOW_CAN_CHANNEL
  #define ESPNOW_CAN_CHANNEL CAN_ESPNOW_DEFAULT_CHANNEL
#endif

/**
 * @brief Node 1 Gateway đọc CAN Bus (TWAI + SN65HVD230) và phát RAW qua ESP-NOW Channel 2.
 */
class CanGateway {
public:
    CanGateway();
    ~CanGateway();

    CanGateway(const CanGateway &) = delete;
    CanGateway &operator=(const CanGateway &) = delete;

    bool begin();
    void end();
    void update();

private:
    static constexpr uint32_t kHeartbeatIntervalMs = 500;
    static constexpr uint32_t kDiagLogIntervalMs   = 500;
    static constexpr uint32_t kReinitIntervalMs    = 5000;
    static constexpr uint32_t kNvsDebounceMs       = 1000;
    static constexpr uint32_t kButtonPollMs        = 20;
    static constexpr uint32_t kLongPressMs         = 1500;
    static constexpr uint32_t kProbeIdleMs         = 1000;
    static constexpr uint32_t kProbeFastMs         = 80;
    static constexpr uint32_t kPoll0110IntervalMs  = 150;
    static constexpr uint32_t kAuxPollIntervalMs   = 600;
    static constexpr uint32_t kExternalTxYieldMs   = 2000;
    static constexpr uint32_t kUdsScanIntervalMs   = 40;
    static constexpr uint32_t kAutoUdsBootDelayMs  = 4000;
    static constexpr uint32_t kKeyOffResetMs       = 4000;
    static constexpr uint32_t kUdsTargetTxId       = 0x18DA10F1UL;
    static constexpr uint32_t kUdsSourceRxId       = 0x18DAF110UL;
    static constexpr size_t   kMaxSavedUdsHits     = 24;

    struct UdsHitRecord {
        uint16_t did;
        uint8_t  len;
        uint8_t  data[24];
    };

    void loadConfigFromNvs();
    void scheduleNvsSave();
    void processNvsSave(uint32_t now);

    void handleButton(uint32_t now);
    void handleSerialInput();
    void executeSerialCommand(const char *cmd);
    void processAutoProbe(uint32_t now);
    void processUdsScan(uint32_t now);
    void sendUdsReadDid(uint16_t did);
    void handleUdsResponse(const CanFrame &frame);
    void recordUdsHit(uint16_t did, const uint8_t *data, uint8_t len);
    void printUdsHitsSummary() const;
    void decodeDid0110(const uint8_t *data, uint8_t len);
    void updateLivePreview(const CanFrame &frame);
    void updateLed(uint32_t now);
    void logDiagnostics(uint32_t now);

    void cycleBitrate();
    void toggleMode();
    bool applyCanConfig(CanBitrate bitrate, CanMode mode);

    static bool isValidBitrate(uint32_t rawRate, CanBitrate &outRate);
    static const char *modeToString(CanMode mode);

    HondaCan _can;
    EspNowCanService _espNow;
    Preferences _prefs;
    bool _initialized;

    CanBitrate _activeBitrate;
    CanMode _activeMode;
    CanBitrate _savedBitrate;
    CanMode _savedMode;
    bool _nvsDirty;
    uint32_t _nvsDirtySinceMs;

    uint32_t _seq;
    uint32_t _framesSinceLastLog;
    uint32_t _lastHeartbeatMs;
    uint32_t _lastDiagLogMs;
    uint32_t _lastReinitAttemptMs;
    uint32_t _lastTxActivityMs;
    uint32_t _lastAutoProbeMs;
    uint32_t _lastExternalTxMs;
    bool     _autoProbeEnabled;
    bool     _rawStreamLog;
    uint8_t  _autoProbeStep;

    CanFrame _lastFrame;
    bool _hasLastFrame;

    // Số liệu giải mã nhanh để hiển thị trực tiếp trên Serial Monitor khi test nổ máy
    uint16_t _liveRpm;
    uint8_t  _liveSpeed;
    uint8_t  _liveTps;
    int16_t  _liveEct;
    int16_t  _liveIat;
    uint8_t  _liveMap;
    float    _liveVolt;
    uint16_t _liveInj;
    bool     _hasLiveData;
    bool     _hasIat;
    bool     _hasMap;
    bool     _hasVolt;
    bool     _hasInj;
    bool     _has0110;
    bool     _pidMapQueried;
    uint8_t  _pidMapStep;
    bool     _autoUdsScanDone;
    bool     _udsTriedExtSession;
    bool     _poll0110Enabled;
    uint32_t _lastPoll0110Ms;
    uint32_t _lastAuxPollMs;
    uint8_t  _auxPollStep;

    // Trạng thái quét UDS Mode 0x22 (non-blocking)
    enum class UdsScanMode : uint8_t {
        IDLE = 0,
        CURATED = 1,
        RANGE = 2
    };
    UdsScanMode _udsScanMode;
    size_t   _udsCuratedIdx;
    uint32_t _udsRangeCur;
    uint32_t _udsRangeEnd;
    uint32_t _lastUdsStepMs;
    uint16_t _udsPendingDid;
    uint16_t _udsHits;
    bool     _udsServiceUnsupportedLogged;
    bool     _udsIsoTpActive;
    uint8_t  _udsIsoTpBuf[64];
    uint8_t  _udsIsoTpExpectedLen;
    uint8_t  _udsIsoTpLen;
    uint32_t _udsIsoTpSourceId;
    UdsHitRecord _udsSavedHits[kMaxSavedUdsHits];
    size_t   _udsSavedCount;
    uint32_t _bootMs;

    // Trạng thái nút BOOT (non-blocking debounce)
    uint32_t _lastButtonPollMs;
    bool _btnLastRaw;
    bool _btnPressed;
    bool _btnLongHandled;
    uint32_t _btnPressStartMs;

    // Bộ đệm lệnh Serial (không dùng String heap động trong loop)
    char _serialBuf[64];
    size_t _serialLen;
};

#endif // ROLE_CAN_READER
