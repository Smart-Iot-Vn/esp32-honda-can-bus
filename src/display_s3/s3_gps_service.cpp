#include "s3_gps_service.h"

#if defined(ROLE_DISPLAY_S3)

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <esp_heap_caps.h>
#include "log.h"

static const char *TAG = "S3Gps";

namespace {

constexpr double kDegToRad = 0.017453292519943295;
constexpr double kMetersPerDegLat = 111319.9;

struct GpsPortProfile {
    int      rxPin;
    int      txPin;
    uint32_t baud;
    const char *label;
};

const GpsPortProfile kProbeProfiles[] = {
    { PIN_GPS_RX,     PIN_GPS_TX,     9600,   "P1 (RX=44, TX=43, 9600)" },
    { PIN_GPS_TX,     PIN_GPS_RX,     9600,   "P1-Swap (RX=43, TX=44, 9600)" },
    { PIN_GPS_RX,     PIN_GPS_TX,     115200, "P1 (RX=44, TX=43, 115200)" },
    { PIN_GPS_TX,     PIN_GPS_RX,     115200, "P1-Swap (RX=43, TX=44, 115200)" },
    { PIN_GPS_ALT_RX, PIN_GPS_ALT_TX, 9600,   "P3/P4 (RX=18, TX=17, 9600)" },
    { PIN_GPS_ALT_TX, PIN_GPS_ALT_RX, 9600,   "P3/P4-Swap (RX=17, TX=18, 9600)" }
};
constexpr size_t kProbeProfileCount = sizeof(kProbeProfiles) / sizeof(kProbeProfiles[0]);

size_t splitCsvFields(char *str, char **outFields, size_t maxFields) {
    if (str == nullptr || outFields == nullptr || maxFields == 0) {
        return 0;
    }
    size_t count = 0;
    outFields[count++] = str;
    for (char *p = str; *p != '\0'; p++) {
        if (*p == ',') {
            *p = '\0';
            if (count < maxFields) {
                outFields[count++] = p + 1;
            }
        } else if (*p == '*') {
            *p = '\0';
            break;
        }
    }
    return count;
}

} // namespace

S3GpsService::S3GpsService()
    : _serial(1),
      _initialized(false),
      _data{},
      _trackRing(nullptr),
      _trackHead(0),
      _trackCount(0),
      _lineBuf{0},
      _lineLen(0),
      _lastByteMs(0),
      _lastFixMs(0),
      _probeStartMs(0),
      _probeIndex(0),
      _lastTrackLat(0.0),
      _lastTrackLon(0.0),
      _hasLastTrack(false) {
}

S3GpsService::~S3GpsService() {
    end();
}

void S3GpsService::openUartProfile(int rxPin, int txPin, uint32_t baud) {
    if (_initialized) {
        _serial.end();
    }
    _lineLen = 0;
    _data.activeRxPin = rxPin;
    _data.activeTxPin = txPin;
    _data.activeBaud = baud;
    _data.rxBytes = 0;
    _serial.setRxBufferSize(1024);
    _serial.begin(baud, SERIAL_8N1, rxPin, txPin);
    _probeStartMs = millis();
}

bool S3GpsService::begin(int rxPin, int txPin, uint32_t baud) {
    end();

    if (rxPin < 0 || txPin < 0) {
        LOG_W(TAG, "Chua cau hinh chan GPIO cho GPS.");
        return false;
    }

    size_t allocBytes = sizeof(S3GpsTrackPoint) * kMaxTrackPoints;
    _trackRing = static_cast<S3GpsTrackPoint *>(
        heap_caps_malloc(allocBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
    );
    if (_trackRing == nullptr) {
        _trackRing = new (std::nothrow) S3GpsTrackPoint[kMaxTrackPoints];
    }
    if (_trackRing == nullptr) {
        LOG_E(TAG, "Khong du bo nho cap phat GPS track buffer!");
        return false;
    }
    memset(_trackRing, 0, allocBytes);

    memset(&_data, 0, sizeof(_data));
    _trackHead = 0;
    _trackCount = 0;
    _lineLen = 0;
    _lastByteMs = 0;
    _lastFixMs = 0;
    _probeIndex = 0;
    _hasLastTrack = false;

    openUartProfile(rxPin, txPin, baud);
    _initialized = true;

    LOG_I(TAG, "GPS UART1 khoi dong tai RX=GPIO %d, TX=GPIO %d (%lu bps). Tu dong do cong neu chua co NMEA.",
          rxPin, txPin, static_cast<unsigned long>(baud));
    return true;
}

void S3GpsService::end() {
    if (_initialized) {
        _serial.end();
        _initialized = false;
    }
    if (_trackRing != nullptr) {
        heap_caps_free(_trackRing);
        _trackRing = nullptr;
    }
    _trackHead = 0;
    _trackCount = 0;
}

void S3GpsService::clearTrack() {
    _trackHead = 0;
    _trackCount = 0;
    _data.tripKm = 0.0f;
    _data.hasOrigin = false;
    _hasLastTrack = false;
    if (_data.hasFix) {
        recordTrackPoint(_data.latitude, _data.longitude);
    }
}

bool S3GpsService::getTrackPoint(size_t index, S3GpsTrackPoint &outPt) const {
    if (_trackRing == nullptr || index >= _trackCount) {
        return false;
    }
    size_t oldest = (_trackHead + kMaxTrackPoints - _trackCount) % kMaxTrackPoints;
    size_t pos = (oldest + index) % kMaxTrackPoints;
    outPt = _trackRing[pos];
    return true;
}

double S3GpsService::distanceMeters(double lat1, double lon1, double lat2, double lon2) {
    double dLat = (lat2 - lat1) * kMetersPerDegLat;
    double meanLatRad = ((lat1 + lat2) * 0.5) * kDegToRad;
    double dLon = (lon2 - lon1) * kMetersPerDegLat * cos(meanLatRad);
    return sqrt(dLat * dLat + dLon * dLon);
}

void S3GpsService::processAutoProbe(uint32_t now) {
    if (_data.portLocked) {
        return;
    }
    if (_data.rxSentences > 0) {
        _data.portLocked = true;
        LOG_I(TAG, ">>> KET NOI MODULE GPS THANH CONG tai RX=GPIO %d, TX=GPIO %d (%lu bps)!",
              _data.activeRxPin, _data.activeTxPin, static_cast<unsigned long>(_data.activeBaud));
        return;
    }

    uint32_t waitMs = (_data.rxBytes > 0) ? (kProbeWindowMs + 1500U) : kProbeWindowMs;
    if (now - _probeStartMs < waitMs) {
        return;
    }

    _probeIndex = (_probeIndex + 1U) % kProbeProfileCount;
    const GpsPortProfile &prof = kProbeProfiles[_probeIndex];
    LOG_W(TAG, "Chua thay NMEA hop le (RX=%lu bytes). Thu chuyen cong GPS -> %s",
          static_cast<unsigned long>(_data.rxBytes), prof.label);
    openUartProfile(prof.rxPin, prof.txPin, prof.baud);
}

void S3GpsService::update(uint32_t now) {
    if (!_initialized) {
        return;
    }

    size_t readCount = 0;
    while (_serial.available() > 0 && readCount < kMaxBytesPerUpdate) {
        int ch = _serial.read();
        if (ch < 0) {
            break;
        }
        readCount++;
        _data.rxBytes++;
        _lastByteMs = now;
        _data.connected = true;

        char c = static_cast<char>(ch);
        if (c == '\r' || c == '\n') {
            if (_lineLen > 0) {
                _lineBuf[_lineLen] = '\0';
                processLine(_lineBuf, now);
                _lineLen = 0;
            }
        } else if (c == '$') {
            _lineBuf[0] = '$';
            _lineLen = 1;
        } else if (_lineLen > 0 && _lineLen < kNmeaLineMaxLen - 1) {
            _lineBuf[_lineLen++] = c;
        }
    }

    if (_data.connected && (_lastByteMs == 0 || (now - _lastByteMs > kConnTimeoutMs))) {
        _data.connected = false;
        _data.hasFix = false;
        _data.satellites = 0;
    } else if (_data.hasFix && (_lastFixMs == 0 || (now - _lastFixMs > kFixTimeoutMs))) {
        _data.hasFix = false;
    }

    processAutoProbe(now);
}

bool S3GpsService::verifyChecksum(const char *line) const {
    if (line == nullptr || line[0] != '$') {
        return false;
    }
    const char *star = strchr(line, '*');
    if (star == nullptr) {
        return false;
    }
    uint8_t calc = 0;
    for (const char *p = line + 1; p < star; p++) {
        calc ^= static_cast<uint8_t>(*p);
    }
    unsigned long expected = strtoul(star + 1, nullptr, 16);
    return (calc == static_cast<uint8_t>(expected & 0xFFU));
}

bool S3GpsService::parseNmeaCoord(const char *coordStr, const char *hemiStr, bool isLon, double &outDeg) {
    if (coordStr == nullptr || coordStr[0] == '\0' || hemiStr == nullptr || hemiStr[0] == '\0') {
        return false;
    }
    double raw = atof(coordStr);
    if (raw <= 0.0) {
        return false;
    }
    int degDigits = isLon ? 3 : 2;
    if (strlen(coordStr) < static_cast<size_t>(degDigits + 2)) {
        return false;
    }
    int deg = static_cast<int>(raw / 100.0);
    double mins = raw - (static_cast<double>(deg) * 100.0);
    double val = static_cast<double>(deg) + (mins / 60.0);

    char h = hemiStr[0];
    if (h == 'S' || h == 's' || h == 'W' || h == 'w') {
        val = -val;
    }
    outDeg = val;
    return true;
}

void S3GpsService::parseUtcTime(const char *timeStr, S3GpsData &data) {
    if (timeStr == nullptr || strlen(timeStr) < 6) {
        return;
    }
    auto twoDigits = [](const char *p) -> uint8_t {
        if (p[0] < '0' || p[0] > '9' || p[1] < '0' || p[1] > '9') {
            return 0;
        }
        return static_cast<uint8_t>((p[0] - '0') * 10 + (p[1] - '0'));
    };
    data.utcHour = twoDigits(timeStr);
    data.utcMin = twoDigits(timeStr + 2);
    data.utcSec = twoDigits(timeStr + 4);
    data.hasTime = true;
}

void S3GpsService::processLine(char *line, uint32_t now) {
    if (!verifyChecksum(line)) {
        return;
    }
    if (_data.rxSentences == 0) {
        LOG_I(TAG, "Nhan cau NMEA dau tien: %s", line);
    }
    _data.rxSentences++;

    char *fields[20] = {nullptr};
    size_t count = splitCsvFields(line, fields, 20);
    if (count < 2 || strlen(fields[0]) < 6) {
        return;
    }

    const char *sentenceType = fields[0] + 3;
    if (strcmp(sentenceType, "RMC") == 0) {
        parseRmc(fields, count, now);
    } else if (strcmp(sentenceType, "GGA") == 0) {
        parseGga(fields, count, now);
    }
}

void S3GpsService::parseRmc(char **fields, size_t fieldCount, uint32_t now) {
    if (fieldCount < 9) {
        return;
    }
    parseUtcTime(fields[1], _data);

    bool active = (fields[2][0] == 'A');
    if (!active) {
        _data.hasFix = false;
        return;
    }

    double lat = 0.0;
    double lon = 0.0;
    if (parseNmeaCoord(fields[3], fields[4], false, lat) &&
        parseNmeaCoord(fields[5], fields[6], true, lon)) {
        _data.latitude = lat;
        _data.longitude = lon;
        _data.hasFix = true;
        _lastFixMs = now;
        recordTrackPoint(lat, lon);
    }

    if (fields[7][0] != '\0') {
        float knots = static_cast<float>(atof(fields[7]));
        _data.speedKmh = (knots < 1.0f) ? 0.0f : (knots * 1.852f);
    }
    if (fields[8][0] != '\0') {
        _data.courseDeg = static_cast<float>(atof(fields[8]));
    }
}

void S3GpsService::parseGga(char **fields, size_t fieldCount, uint32_t now) {
    if (fieldCount < 10) {
        return;
    }
    parseUtcTime(fields[1], _data);

    int fixQuality = atoi(fields[6]);
    if (fields[7][0] != '\0') {
        _data.satellites = static_cast<uint8_t>(atoi(fields[7]));
    }
    if (fields[8][0] != '\0') {
        _data.hdop = static_cast<float>(atof(fields[8]));
    }
    if (fields[9][0] != '\0') {
        _data.altitudeM = static_cast<float>(atof(fields[9]));
    }

    if (fixQuality <= 0) {
        _data.hasFix = false;
        return;
    }

    double lat = 0.0;
    double lon = 0.0;
    if (parseNmeaCoord(fields[2], fields[3], false, lat) &&
        parseNmeaCoord(fields[4], fields[5], true, lon)) {
        _data.latitude = lat;
        _data.longitude = lon;
        _data.hasFix = true;
        _lastFixMs = now;
    }
}

void S3GpsService::recordTrackPoint(double lat, double lon) {
    if (_trackRing == nullptr) {
        return;
    }
    if (!_data.hasOrigin) {
        _data.originLat = lat;
        _data.originLon = lon;
        _data.hasOrigin = true;
    }

    if (_hasLastTrack) {
        double stepM = distanceMeters(_lastTrackLat, _lastTrackLon, lat, lon);
        if (stepM < kMinTrackStepMeters) {
            return;
        }
        if (stepM < 500.0) {
            _data.tripKm += static_cast<float>(stepM / 1000.0);
        }
    }

    _trackRing[_trackHead] = {lat, lon};
    _trackHead = (_trackHead + 1) % kMaxTrackPoints;
    if (_trackCount < kMaxTrackPoints) {
        _trackCount++;
    }
    _lastTrackLat = lat;
    _lastTrackLon = lon;
    _hasLastTrack = true;
}

#endif // ROLE_DISPLAY_S3
