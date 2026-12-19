#pragma once

#if defined(ROLE_DISPLAY_NODE) || defined(ROLE_DISPLAY_S3)

#include <Arduino.h>
#include <EspHondaCanBus.h>

enum class TelemetrySource : uint8_t {
    NONE = 0,
    OBD2 = 1,
    UDS_HONDA = 2
};

struct CanIdEntry {
    uint32_t id;
    bool     extd;
    uint8_t  dlc;
    uint8_t  data[CAN_MAX_DLC];
    uint32_t count;
    uint32_t lastSeenMs;
};

struct FreezeFrameData {
    bool     valid;
    char     dtc[6];
    uint16_t rpm;
    uint8_t  speed;
    int8_t   ect;
    uint8_t  tps;
    uint8_t  map;
    uint32_t capturedAtMs;
};

struct CanDashboardModel {
    static constexpr size_t kMaxDtcs = 8;

    CanTelemetryData telemetry;
    bool             hasDecodedTelemetry;
    TelemetrySource  source;

    // Cờ báo thông số thực tế đã nhận được từ ECU
    bool             hasEct;
    bool             hasIat;
    bool             hasMap;
    bool             hasVolt;
    bool             hasInj;
    bool             hasLoad;
    bool             hasTiming;
    bool             hasStft;
    bool             hasO2;

    // Các thông số mở rộng giải mã thêm (Honda DID 0x0110 / OBD-II)
    uint16_t         injectorRaw;
    uint8_t          engineLoad;
    float            timingAdvance;
    float            stft;
    float            o2Voltage;

    // Tín hiệu mở rộng tùy chọn (xăng / xi nhan nếu gắn phần cứng phụ)
    uint8_t          fuelLevel;
    bool             hasFuel;
    bool             turnLeft;
    bool             turnRight;
    bool             hasTurnSignals;

    // Chẩn đoán mã lỗi (DTC) & Freeze Frame
    char             dtcCodes[kMaxDtcs][6];
    uint8_t          dtcCount;
    uint8_t          pendingDtcCount;
    bool             dtcChecked;
    uint32_t         dtcLastReadMs;
    uint32_t         dtcClearedAtMs;
    FreezeFrameData  freezeFrame;

    // Thống kê Peak / Trip tích lũy tại Dashboard
    uint16_t         maxRpm;
    uint8_t          maxSpeed;
    int16_t          maxEct;
    bool             hasMaxEct;
    float            minVolt;
    float            maxVolt;
    bool             hasVoltRange;
    uint32_t         engineRunMs;
    float            tripKm;

    // Trạng thái Node 1 (Reader) & link ESP-NOW
    CanBusState      readerBusState;
    uint32_t         readerBitrate;
    CanMode          readerMode;
    uint32_t         readerRxCount;
    uint32_t         espNowRxCount;
    uint32_t         espNowDropped;
    uint32_t         fps;
    uint32_t         lastFrameMs;
    uint8_t          uniqueIdCount;
};

/**
 * @brief Bộ phân tích, thống kê CAN ID và giải mã gói tin CanPacket (OBD-II + ISO-TP UDS Honda + DTC).
 */
class CanDecoder {
public:
    static constexpr size_t kMaxTrackedIds = 32;

    CanDecoder();
    ~CanDecoder() = default;

    void reset();
    void resetTripStats();
    void processPacket(const CanPacket &packet, uint32_t espNowDropped = 0);
    void update(uint32_t now);

    const CanDashboardModel &getModel() const { return _model; }
    size_t getTrackedCount() const { return _trackedCount; }
    const CanIdEntry *getTrackedEntry(size_t index) const;
    size_t getMostRecentEntries(const CanIdEntry *outEntries[], size_t maxCount) const;
    static const char *sourceToBadge(TelemetrySource src);
    static void formatDtcCode(uint8_t b0, uint8_t b1, char outCode[6]);

private:
    static constexpr size_t   kIsoTpBufSize   = 96;
    static constexpr uint32_t kIsoTpTimeoutMs = 1000;
    static constexpr uint32_t kSpeedStaleMs   = 3500;
    static constexpr uint32_t kRpmStaleMs     = 3500;
    static constexpr uint32_t kBusStaleMs     = 3500;

    void trackCanFrame(const CanFrame &frame, uint32_t now);
    void decodeCanFrame(const CanFrame &frame, uint32_t now);
    bool handleIsoTpFrame(const CanFrame &frame, uint32_t now);
    bool decodeObd2Response(const CanFrame &frame, uint32_t now);
    bool decodeFreezeFrameResponse(const CanFrame &frame, uint32_t now);
    bool decodeDtcPayload(const uint8_t *payload, uint16_t len, uint32_t now);
    bool decodeUdsSingleFrame(const CanFrame &frame, uint32_t now);
    bool decodeHondaDid0110(const uint8_t *data, uint8_t len, uint32_t now);
    void updatePeakStats(uint32_t now);

    CanDashboardModel _model;
    CanIdEntry _trackedIds[kMaxTrackedIds];
    size_t _trackedCount;

    // Bộ ghép khung ISO-TP multi-frame (nằm trên object, không cấp phát stack)
    bool     _isoTpActive;
    uint8_t  _isoTpBuf[kIsoTpBufSize];
    uint16_t _isoTpExpectedLen;
    uint16_t _isoTpLen;
    uint8_t  _isoTpNextSeq;
    uint32_t _isoTpSourceId;
    uint32_t _isoTpStartMs;

    uint32_t _framesThisWindow;
    uint32_t _fpsWindowStartMs;
    uint32_t _lastRpmUpdateMs;
    uint32_t _lastSpeedUpdateMs;
    uint32_t _lastRunTickMs;
};

#endif // ROLE_DISPLAY_NODE || ROLE_DISPLAY_S3
