#pragma once

#if defined(ROLE_DISPLAY_S3)

#include <Arduino.h>
#include "pin_config.h"

struct S3GpsTrackPoint {
    double lat;
    double lon;
};

struct S3GpsData {
    bool     connected;
    bool     hasFix;
    uint8_t  satellites;
    float    hdop;
    double   latitude;
    double   longitude;
    float    altitudeM;
    float    speedKmh;
    float    courseDeg;
    bool     hasTime;
    uint8_t  utcHour;
    uint8_t  utcMin;
    uint8_t  utcSec;
    uint32_t rxSentences;
    uint32_t rxBytes;
    float    tripKm;
    bool     hasOrigin;
    double   originLat;
    double   originLon;
    int      activeRxPin;
    int      activeTxPin;
    uint32_t activeBaud;
    bool     portLocked;
};

/**
 * @brief Dịch vụ đọc và giải mã NMEA-0183 (RMC/GGA) qua UART1 cho ESP32-S3, tự dò chân P1/P3 nếu chưa có tín hiệu.
 */
class S3GpsService {
public:
    static constexpr size_t kMaxTrackPoints = 180;

    S3GpsService();
    ~S3GpsService();

    S3GpsService(const S3GpsService &) = delete;
    S3GpsService &operator=(const S3GpsService &) = delete;

    bool begin(int rxPin = PIN_GPS_RX, int txPin = PIN_GPS_TX, uint32_t baud = GPS_UART_BAUD);
    void end();
    void update(uint32_t now);

    void clearTrack();
    const S3GpsData &getData() const { return _data; }
    size_t getTrackCount() const { return _trackCount; }
    bool getTrackPoint(size_t index, S3GpsTrackPoint &outPt) const;

    static double distanceMeters(double lat1, double lon1, double lat2, double lon2);

private:
    static constexpr size_t   kNmeaLineMaxLen     = 128;
    static constexpr size_t   kMaxBytesPerUpdate  = 256;
    static constexpr uint32_t kConnTimeoutMs      = 3500;
    static constexpr uint32_t kFixTimeoutMs       = 3500;
    static constexpr uint32_t kProbeWindowMs      = 3000;
    static constexpr double   kMinTrackStepMeters = 5.0;

    void openUartProfile(int rxPin, int txPin, uint32_t baud);
    void processAutoProbe(uint32_t now);
    void processLine(char *line, uint32_t now);
    bool verifyChecksum(const char *line) const;
    void parseRmc(char **fields, size_t fieldCount, uint32_t now);
    void parseGga(char **fields, size_t fieldCount, uint32_t now);
    void recordTrackPoint(double lat, double lon);

    static bool parseNmeaCoord(const char *coordStr, const char *hemiStr, bool isLon, double &outDeg);
    static void parseUtcTime(const char *timeStr, S3GpsData &data);

    HardwareSerial   _serial;
    bool             _initialized;
    S3GpsData        _data;
    S3GpsTrackPoint *_trackRing;
    size_t           _trackHead;
    size_t           _trackCount;

    char             _lineBuf[kNmeaLineMaxLen];
    size_t           _lineLen;
    uint32_t         _lastByteMs;
    uint32_t         _lastFixMs;
    uint32_t         _probeStartMs;
    size_t           _probeIndex;
    double           _lastTrackLat;
    double           _lastTrackLon;
    bool             _hasLastTrack;
};

#endif // ROLE_DISPLAY_S3
