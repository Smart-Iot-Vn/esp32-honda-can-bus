#include "fake_can_ecu.h"

#if defined(ROLE_CAN_SIMULATOR)

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "log.h"

static const char *TAG = "FakeCanEcu";

namespace {

int16_t clampInt16(int32_t v, int16_t lo, int16_t hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return static_cast<int16_t>(v);
}

float clampFloat(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

uint8_t clampU8(int32_t v) {
    if (v < 0) return 0;
    if (v > 255) return 255;
    return static_cast<uint8_t>(v);
}

void toUpperCopy(char *dst, size_t dstSize, const char *src) {
    if (dst == nullptr || dstSize == 0) return;
    if (src == nullptr) {
        dst[0] = '\0';
        return;
    }
    size_t i = 0;
    for (; i < dstSize - 1 && src[i] != '\0'; i++) {
        char c = src[i];
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
        dst[i] = c;
    }
    dst[i] = '\0';
}

} // namespace

FakeCanEcu::FakeCanEcu()
    : _engineRunning(false),
      _rpm(0),
      _speed(0),
      _throttle(0.0f),
      _coolantTemp(45),
      _intakeTemp(37),
      _batteryVoltage(12.5f),
      _engineLoad(0),
      _mapKpa(101),
      _timingAdvance(0.0f),
      _fuelTrim(0.0f),
      _o2Voltage(0.45f),
      _injectorRaw(0),
      _injectorOverridden(false),
      _distanceWithMilKm(12),
      _milActive(false),
      _activeDtc("NONE"),
      _freezeFrame{1500, 0, 105, 9.8f, 45} {
}

void FakeCanEcu::resetToKeyOn() {
    _engineRunning = false;
    _rpm = 0;
    _speed = 0;
    _throttle = 0.0f;
    _coolantTemp = 45;
    _intakeTemp = 37;
    _batteryVoltage = 12.5f;
    _engineLoad = 0;
    _mapKpa = 101;
    _timingAdvance = 0.0f;
    _fuelTrim = 0.0f;
    _o2Voltage = 0.45f;
    _injectorRaw = 0;
    _injectorOverridden = false;
}

void FakeCanEcu::applyPreset(SimPreset preset) {
    switch (preset) {
        case SimPreset::STOPPED:
            resetToKeyOn();
            break;

        case SimPreset::IDLE:
            _engineRunning = true;
            _rpm = 1500;
            _speed = 0;
            _throttle = 9.8f;
            _coolantTemp = 105;
            _intakeTemp = 37;
            _batteryVoltage = 14.2f;
            _mapKpa = 45;
            _timingAdvance = 9.5f;
            _fuelTrim = 0.0f;
            _o2Voltage = 0.48f;
            _engineLoad = 18;
            _injectorOverridden = false;
            recalculateDerived();
            break;

        case SimPreset::CRUISE:
            _engineRunning = true;
            _rpm = 5000;
            _speed = 60;
            _throttle = 30.0f;
            _coolantTemp = 105;
            _intakeTemp = 36;
            _batteryVoltage = 14.2f;
            _mapKpa = 82;
            _timingAdvance = 22.0f;
            _fuelTrim = 0.0f;
            _o2Voltage = 0.62f;
            _engineLoad = 48;
            _injectorOverridden = false;
            recalculateDerived();
            break;

        case SimPreset::ACCEL:
            _engineRunning = true;
            _rpm = 8200;
            _speed = 112;
            _throttle = 85.0f;
            _coolantTemp = 106;
            _intakeTemp = 38;
            _batteryVoltage = 14.3f;
            _mapKpa = 94;
            _timingAdvance = 28.5f;
            _fuelTrim = 1.5f;
            _o2Voltage = 0.85f;
            _engineLoad = 82;
            _injectorOverridden = false;
            recalculateDerived();
            break;

        case SimPreset::FAULT:
            if (!_engineRunning) {
                _engineRunning = true;
                _rpm = 1500;
                _speed = 0;
                _throttle = 9.8f;
                _batteryVoltage = 14.1f;
            }
            _coolantTemp = 118;
            _mapKpa = 50;
            _timingAdvance = 8.5f;
            _distanceWithMilKm = 12;
            _milActive = true;
            strncpy(_activeDtc, "P0115", sizeof(_activeDtc) - 1);
            _activeDtc[sizeof(_activeDtc) - 1] = '\0';
            _injectorOverridden = false;
            recalculateDerived();
            captureFreezeFrame();
            break;
    }
}

void FakeCanEcu::setEngineRunning(bool running) {
    _engineRunning = running;
    if (!running) {
        _rpm = 0;
        _speed = 0;
        _throttle = 0.0f;
        _engineLoad = 0;
        _injectorRaw = 0;
        _batteryVoltage = 12.5f;
        _mapKpa = 101;
        _timingAdvance = 0.0f;
    } else if (_rpm == 0) {
        applyPreset(SimPreset::IDLE);
    }
}

void FakeCanEcu::setRpm(uint16_t rpm) {
    _rpm = (rpm > 12000) ? 12000 : rpm;
    _engineRunning = (_rpm > 0);
    recalculateDerived();
}

void FakeCanEcu::setSpeed(uint8_t speed) {
    _speed = speed;
}

void FakeCanEcu::setThrottle(float throttle) {
    _throttle = clampFloat(throttle, 0.0f, 100.0f);
    recalculateDerived();
}

void FakeCanEcu::setCoolantTemp(int16_t temp) {
    _coolantTemp = clampInt16(temp, -40, 215);
}

void FakeCanEcu::setIntakeTemp(int16_t temp) {
    _intakeTemp = clampInt16(temp, -40, 215);
}

void FakeCanEcu::setBatteryVoltage(float voltage) {
    _batteryVoltage = clampFloat(voltage, 0.0f, 24.0f);
}

void FakeCanEcu::setEngineLoad(uint8_t load) {
    _engineLoad = (load > 100) ? 100 : load;
}

void FakeCanEcu::setMapKpa(uint8_t kpa) {
    _mapKpa = kpa;
}

void FakeCanEcu::setTimingAdvance(float deg) {
    _timingAdvance = clampFloat(deg, -64.0f, 63.5f);
}

void FakeCanEcu::setFuelTrim(float trim) {
    _fuelTrim = clampFloat(trim, -100.0f, 99.2f);
}

void FakeCanEcu::setO2Voltage(float volts) {
    _o2Voltage = clampFloat(volts, 0.0f, 1.275f);
}

void FakeCanEcu::setInjectorRaw(uint16_t inj) {
    _injectorRaw = inj;
    _injectorOverridden = true;
}

void FakeCanEcu::setDistanceWithMilKm(uint16_t km) {
    _distanceWithMilKm = km;
}

void FakeCanEcu::setMil(bool active) {
    _milActive = active;
    if (active) {
        captureFreezeFrame();
    }
}

void FakeCanEcu::setActiveDtc(const char *dtc) {
    if (dtc == nullptr || dtc[0] == '\0') {
        strncpy(_activeDtc, "NONE", sizeof(_activeDtc) - 1);
        _activeDtc[sizeof(_activeDtc) - 1] = '\0';
        return;
    }

    char upper[8] = {0};
    toUpperCopy(upper, sizeof(upper), dtc);
    strncpy(_activeDtc, upper, sizeof(_activeDtc) - 1);
    _activeDtc[sizeof(_activeDtc) - 1] = '\0';

    if (strcmp(_activeDtc, "NONE") != 0 && strlen(_activeDtc) >= 5) {
        _milActive = true;
        captureFreezeFrame();
    } else {
        strncpy(_activeDtc, "NONE", sizeof(_activeDtc) - 1);
    }
}

void FakeCanEcu::clearDtcs() {
    strncpy(_activeDtc, "NONE", sizeof(_activeDtc) - 1);
    _activeDtc[sizeof(_activeDtc) - 1] = '\0';
    _milActive = false;
    LOG_I(TAG, "Da xoa ma loi DTC & tat den MIL.");
}

void FakeCanEcu::recalculateDerived() {
    uint32_t loadCalc = (static_cast<uint32_t>(_rpm) * 50UL) / 11000UL +
                        static_cast<uint32_t>(_throttle * 0.5f);
    _engineLoad = (loadCalc > 100UL) ? 100 : static_cast<uint8_t>(loadCalc);

    if (!_injectorOverridden) {
        if (_rpm == 0) {
            _injectorRaw = 0;
        } else {
            // Ước lượng thời gian phun nhiên liệu SH350i (2200 us ở galanti -> ~11500 us khi WOT)
            uint32_t baseInj = 1900UL + (static_cast<uint32_t>(_rpm) * 45UL) / 100UL +
                               static_cast<uint32_t>(_throttle * 55.0f);
            _injectorRaw = (baseInj > 65000UL) ? 65000 : static_cast<uint16_t>(baseInj);
        }
    }
}

void FakeCanEcu::captureFreezeFrame() {
    _freezeFrame.rpm = _rpm;
    _freezeFrame.speed = _speed;
    _freezeFrame.coolantTemp = _coolantTemp;
    _freezeFrame.throttle = _throttle;
    _freezeFrame.mapKpa = _mapKpa;
}

void FakeCanEcu::encodeDtcBytes(uint8_t &outB0, uint8_t &outB1) const {
    if (strcmp(_activeDtc, "NONE") == 0 || strlen(_activeDtc) < 5) {
        outB0 = 0x00;
        outB1 = 0x00;
        return;
    }

    uint8_t typeBits = 0x00; // P
    if (_activeDtc[0] == 'C') typeBits = 0x01;
    else if (_activeDtc[0] == 'B') typeBits = 0x02;
    else if (_activeDtc[0] == 'U') typeBits = 0x03;

    uint32_t codeNum = static_cast<uint32_t>(strtoul(_activeDtc + 1, nullptr, 16));
    outB0 = static_cast<uint8_t>(((typeBits & 0x03U) << 6) | ((codeNum >> 8) & 0x3FU));
    outB1 = static_cast<uint8_t>(codeNum & 0xFFU);
}

bool FakeCanEcu::handleSetCommand(const char *cmd, char *outFeedback, size_t feedbackSize) {
    if (cmd == nullptr || strncmp(cmd, "#SET ", 5) != 0) {
        return false;
    }

    const char *p = cmd + 5;
    while (*p == ' ') p++;
    const char *space = strchr(p, ' ');
    if (space == nullptr) {
        if (outFeedback != nullptr && feedbackSize > 0) {
            snprintf(outFeedback, feedbackSize, "#ERR INVALID FORMAT");
        }
        return true;
    }

    char paramRaw[24] = {0};
    size_t pLen = static_cast<size_t>(space - p);
    if (pLen >= sizeof(paramRaw)) pLen = sizeof(paramRaw) - 1;
    memcpy(paramRaw, p, pLen);
    paramRaw[pLen] = '\0';

    char param[24] = {0};
    toUpperCopy(param, sizeof(param), paramRaw);

    const char *val = space + 1;
    while (*val == ' ') val++;

    if (strcmp(param, "RPM") == 0) {
        setRpm(static_cast<uint16_t>(strtoul(val, nullptr, 10)));
        snprintf(outFeedback, feedbackSize, "#OK RPM=%u", static_cast<unsigned>(_rpm));
    } else if (strcmp(param, "SPEED") == 0) {
        setSpeed(static_cast<uint8_t>(strtoul(val, nullptr, 10)));
        snprintf(outFeedback, feedbackSize, "#OK SPEED=%u", static_cast<unsigned>(_speed));
    } else if (strcmp(param, "THROTTLE") == 0 || strcmp(param, "TPS") == 0) {
        setThrottle(strtof(val, nullptr));
        snprintf(outFeedback, feedbackSize, "#OK THROTTLE=%.1f", _throttle);
    } else if (strcmp(param, "COOLANT") == 0 || strcmp(param, "ECT") == 0) {
        setCoolantTemp(static_cast<int16_t>(strtol(val, nullptr, 10)));
        snprintf(outFeedback, feedbackSize, "#OK COOLANT=%d", static_cast<int>(_coolantTemp));
    } else if (strcmp(param, "IAT") == 0) {
        setIntakeTemp(static_cast<int16_t>(strtol(val, nullptr, 10)));
        snprintf(outFeedback, feedbackSize, "#OK IAT=%d", static_cast<int>(_intakeTemp));
    } else if (strcmp(param, "VOLTAGE") == 0 || strcmp(param, "VOLT") == 0) {
        setBatteryVoltage(strtof(val, nullptr));
        snprintf(outFeedback, feedbackSize, "#OK VOLTAGE=%.1f", _batteryVoltage);
    } else if (strcmp(param, "LOAD") == 0) {
        setEngineLoad(static_cast<uint8_t>(strtoul(val, nullptr, 10)));
        snprintf(outFeedback, feedbackSize, "#OK LOAD=%u", static_cast<unsigned>(_engineLoad));
    } else if (strcmp(param, "MAP") == 0) {
        setMapKpa(static_cast<uint8_t>(strtoul(val, nullptr, 10)));
        snprintf(outFeedback, feedbackSize, "#OK MAP=%u", static_cast<unsigned>(_mapKpa));
    } else if (strcmp(param, "TIMING") == 0) {
        setTimingAdvance(strtof(val, nullptr));
        snprintf(outFeedback, feedbackSize, "#OK TIMING=%.1f", _timingAdvance);
    } else if (strcmp(param, "STFT") == 0) {
        setFuelTrim(strtof(val, nullptr));
        snprintf(outFeedback, feedbackSize, "#OK STFT=%.1f", _fuelTrim);
    } else if (strcmp(param, "O2") == 0) {
        setO2Voltage(strtof(val, nullptr));
        snprintf(outFeedback, feedbackSize, "#OK O2=%.3f", _o2Voltage);
    } else if (strcmp(param, "INJ") == 0) {
        setInjectorRaw(static_cast<uint16_t>(strtoul(val, nullptr, 10)));
        snprintf(outFeedback, feedbackSize, "#OK INJ=%u", static_cast<unsigned>(_injectorRaw));
    } else if (strcmp(param, "MILDIST") == 0) {
        setDistanceWithMilKm(static_cast<uint16_t>(strtoul(val, nullptr, 10)));
        snprintf(outFeedback, feedbackSize, "#OK MILDIST=%u", static_cast<unsigned>(_distanceWithMilKm));
    } else if (strcmp(param, "MIL") == 0) {
        bool m = (atoi(val) != 0) || (strcmp(val, "ON") == 0) || (strcmp(val, "true") == 0);
        setMil(m);
        snprintf(outFeedback, feedbackSize, "#OK MIL=%d", _milActive ? 1 : 0);
    } else if (strcmp(param, "DTC") == 0) {
        setActiveDtc(val);
        snprintf(outFeedback, feedbackSize, "#OK DTC=%s", _activeDtc);
    } else if (strcmp(param, "ENGINE") == 0) {
        bool eng = (atoi(val) != 0) || (strcmp(val, "ON") == 0);
        setEngineRunning(eng);
        snprintf(outFeedback, feedbackSize, "#OK ENGINE=%d", _engineRunning ? 1 : 0);
    } else {
        snprintf(outFeedback, feedbackSize, "#ERR UNKNOWN PARAM %s", param);
    }

    return true;
}

void FakeCanEcu::buildDid0110IsoTpPayload(uint8_t outBuf[kDid0110TotalLen]) const {
    if (outBuf == nullptr) {
        return;
    }

    memset(outBuf, 0, kDid0110TotalLen);
    outBuf[0] = 0x62; // Positive response for Service 0x22
    outBuf[1] = 0x01; // DID MSB
    outBuf[2] = 0x10; // DID LSB

    uint8_t *d = &outBuf[3]; // 56 bytes payload khớp CanDecoder::decodeHondaDid0110
    d[8]  = static_cast<uint8_t>((_rpm >> 8) & 0xFF);
    d[9]  = static_cast<uint8_t>(_rpm & 0xFF);
    d[10] = clampU8(lroundf((_throttle * 255.0f) / 100.0f));
    d[20] = clampU8(_coolantTemp + 40);
    d[24] = clampU8(_intakeTemp + 40);
    d[26] = _mapKpa;
    d[29] = clampU8(lroundf(_batteryVoltage * 10.0f));
    d[30] = _speed;
    d[32] = static_cast<uint8_t>((_injectorRaw >> 8) & 0xFF);
    d[33] = static_cast<uint8_t>(_injectorRaw & 0xFF);
}

bool FakeCanEcu::buildObdMode01Frame(uint8_t pid, bool extd, CanFrame &outFrame) const {
    memset(&outFrame, 0, sizeof(outFrame));
    outFrame.id = extd ? kUds29RespId : kObd11RespId;
    outFrame.extd = extd;
    outFrame.rtr = false;
    outFrame.dlc = CAN_MAX_DLC;
    memset(outFrame.data, 0x55, CAN_MAX_DLC);

    uint8_t payload[4] = {0};
    uint8_t payloadLen = 0;

    switch (pid) {
        case 0x00: // Supported PIDs [01-20]
            payload[0] = 0x9C;
            payload[1] = 0x3E;
            payload[2] = 0x88;
            payload[3] = 0x11;
            payloadLen = 4;
            break;

        case 0x01: // Monitor status / MIL
            payload[0] = _milActive ? 0x81 : 0x00;
            payload[1] = 0x07;
            payload[2] = 0xE1;
            payload[3] = 0x00;
            payloadLen = 4;
            break;

        case 0x04: // Calculated Engine Load
            payload[0] = clampU8(lroundf((_engineLoad * 255.0f) / 100.0f));
            payloadLen = 1;
            break;

        case 0x05: // Coolant Temp
            payload[0] = clampU8(_coolantTemp + 40);
            payloadLen = 1;
            break;

        case 0x06: // STFT Bank 1
            payload[0] = clampU8(lroundf(_fuelTrim * 1.28f + 128.0f));
            payloadLen = 1;
            break;

        case 0x0B: // Intake MAP (kPa)
            payload[0] = _mapKpa;
            payloadLen = 1;
            break;

        case 0x0C: { // Engine RPM ((256*A + B)/4)
            uint16_t raw = static_cast<uint16_t>(_rpm * 4U);
            payload[0] = static_cast<uint8_t>((raw >> 8) & 0xFF);
            payload[1] = static_cast<uint8_t>(raw & 0xFF);
            payloadLen = 2;
            break;
        }

        case 0x0D: // Speed (km/h)
            payload[0] = _speed;
            payloadLen = 1;
            break;

        case 0x0E: // Ignition Timing Advance
            payload[0] = clampU8(lroundf((_timingAdvance + 64.0f) * 2.0f));
            payloadLen = 1;
            break;

        case 0x0F: // Intake Air Temp
            payload[0] = clampU8(_intakeTemp + 40);
            payloadLen = 1;
            break;

        case 0x11: // Throttle Position
            payload[0] = clampU8(lroundf((_throttle * 255.0f) / 100.0f));
            payloadLen = 1;
            break;

        case 0x14: // O2 Sensor 1 Voltage (0.005V per bit)
            payload[0] = clampU8(lroundf(_o2Voltage / 0.005f));
            payload[1] = 0x80;
            payloadLen = 2;
            break;

        case 0x1C: // OBD Standard (ISO 15765-4 CAN)
            payload[0] = 0x06;
            payloadLen = 1;
            break;

        case 0x20: // Supported PIDs [21-40]
            payload[0] = 0x80;
            payload[1] = 0x00;
            payload[2] = 0x00;
            payload[3] = 0x01;
            payloadLen = 4;
            break;

        case 0x21: { // Distance with MIL
            uint16_t dist = _milActive ? _distanceWithMilKm : 0;
            payload[0] = static_cast<uint8_t>((dist >> 8) & 0xFF);
            payload[1] = static_cast<uint8_t>(dist & 0xFF);
            payloadLen = 2;
            break;
        }

        case 0x40: // Supported PIDs [41-60]
            payload[0] = 0x40;
            payload[1] = 0x00;
            payload[2] = 0x00;
            payload[3] = 0x00;
            payloadLen = 4;
            break;

        case 0x42: { // Control Module Voltage
            uint16_t raw = static_cast<uint16_t>(lroundf(_batteryVoltage * 1000.0f));
            payload[0] = static_cast<uint8_t>((raw >> 8) & 0xFF);
            payload[1] = static_cast<uint8_t>(raw & 0xFF);
            payloadLen = 2;
            break;
        }

        default:
            return false;
    }

    outFrame.data[0] = static_cast<uint8_t>(2U + payloadLen);
    outFrame.data[1] = 0x41;
    outFrame.data[2] = pid;
    for (uint8_t i = 0; i < payloadLen; i++) {
        outFrame.data[3 + i] = payload[i];
    }
    outFrame.timestampMs = millis();
    return true;
}

bool FakeCanEcu::buildObdMode02Frame(uint8_t pid, bool extd, CanFrame &outFrame) const {
    memset(&outFrame, 0, sizeof(outFrame));
    outFrame.id = extd ? kUds29RespId : kObd11RespId;
    outFrame.extd = extd;
    outFrame.rtr = false;
    outFrame.dlc = CAN_MAX_DLC;
    memset(outFrame.data, 0x55, CAN_MAX_DLC);

    uint8_t b0 = 0;
    uint8_t b1 = 0;
    encodeDtcBytes(b0, b1);

    outFrame.data[1] = 0x42; // Mode 02 response
    outFrame.data[2] = pid;
    outFrame.data[3] = 0x00; // Freeze frame #0

    switch (pid) {
        case 0x02: // DTC that caused Freeze Frame
            outFrame.data[0] = 0x05;
            outFrame.data[4] = _milActive ? b0 : 0x00;
            outFrame.data[5] = _milActive ? b1 : 0x00;
            break;

        case 0x0C: {
            uint16_t raw = static_cast<uint16_t>(_freezeFrame.rpm * 4U);
            outFrame.data[0] = 0x05;
            outFrame.data[4] = static_cast<uint8_t>((raw >> 8) & 0xFF);
            outFrame.data[5] = static_cast<uint8_t>(raw & 0xFF);
            break;
        }

        case 0x0D:
            outFrame.data[0] = 0x04;
            outFrame.data[4] = _freezeFrame.speed;
            break;

        case 0x05:
            outFrame.data[0] = 0x04;
            outFrame.data[4] = clampU8(_freezeFrame.coolantTemp + 40);
            break;

        case 0x11:
            outFrame.data[0] = 0x04;
            outFrame.data[4] = clampU8(lroundf((_freezeFrame.throttle * 255.0f) / 100.0f));
            break;

        case 0x0B:
            outFrame.data[0] = 0x04;
            outFrame.data[4] = _freezeFrame.mapKpa;
            break;

        default:
            return false;
    }

    outFrame.timestampMs = millis();
    return true;
}

bool FakeCanEcu::buildObdDtcFrame(uint8_t serviceReq, bool extd, CanFrame &outFrame) const {
    if (serviceReq != 0x03 && serviceReq != 0x07) {
        return false;
    }

    memset(&outFrame, 0, sizeof(outFrame));
    outFrame.id = extd ? kUds29RespId : kObd11RespId;
    outFrame.extd = extd;
    outFrame.rtr = false;
    outFrame.dlc = CAN_MAX_DLC;
    memset(outFrame.data, 0x55, CAN_MAX_DLC);

    uint8_t respService = static_cast<uint8_t>(serviceReq + 0x40U);
    bool hasFault = _milActive && (strcmp(_activeDtc, "NONE") != 0) && (strlen(_activeDtc) >= 5);

    if (!hasFault) {
        outFrame.data[0] = 0x02;
        outFrame.data[1] = respService;
        outFrame.data[2] = 0x00;
    } else {
        uint8_t b0 = 0;
        uint8_t b1 = 0;
        encodeDtcBytes(b0, b1);
        outFrame.data[0] = 0x04;
        outFrame.data[1] = respService;
        outFrame.data[2] = 0x01;
        outFrame.data[3] = b0;
        outFrame.data[4] = b1;
    }

    outFrame.timestampMs = millis();
    return true;
}

bool FakeCanEcu::buildUdsSingleFrame(uint16_t did, CanFrame &outFrame) const {
    memset(&outFrame, 0, sizeof(outFrame));
    outFrame.id = kUds29RespId;
    outFrame.extd = true;
    outFrame.rtr = false;
    outFrame.dlc = CAN_MAX_DLC;
    memset(outFrame.data, 0x55, CAN_MAX_DLC);

    outFrame.data[1] = 0x62;
    outFrame.data[2] = static_cast<uint8_t>((did >> 8) & 0xFF);
    outFrame.data[3] = static_cast<uint8_t>(did & 0xFF);

    switch (did) {
        case 0xF405:
            outFrame.data[0] = 0x04;
            outFrame.data[4] = clampU8(_coolantTemp + 40);
            break;
        case 0xF40B:
            outFrame.data[0] = 0x04;
            outFrame.data[4] = _mapKpa;
            break;
        case 0xF40C: {
            uint16_t raw = static_cast<uint16_t>(_rpm * 4U);
            outFrame.data[0] = 0x05;
            outFrame.data[4] = static_cast<uint8_t>((raw >> 8) & 0xFF);
            outFrame.data[5] = static_cast<uint8_t>(raw & 0xFF);
            break;
        }
        case 0xF40D:
            outFrame.data[0] = 0x04;
            outFrame.data[4] = _speed;
            break;
        case 0xF40F:
            outFrame.data[0] = 0x04;
            outFrame.data[4] = clampU8(_intakeTemp + 40);
            break;
        case 0xF411:
            outFrame.data[0] = 0x04;
            outFrame.data[4] = clampU8(lroundf((_throttle * 255.0f) / 100.0f));
            break;
        case 0xF442: {
            uint16_t raw = static_cast<uint16_t>(lroundf(_batteryVoltage * 1000.0f));
            outFrame.data[0] = 0x05;
            outFrame.data[4] = static_cast<uint8_t>((raw >> 8) & 0xFF);
            outFrame.data[5] = static_cast<uint8_t>(raw & 0xFF);
            break;
        }
        default:
            return false;
    }

    outFrame.timestampMs = millis();
    return true;
}

const char *FakeCanEcu::presetToString(SimPreset preset) {
    switch (preset) {
        case SimPreset::STOPPED: return "STOPPED";
        case SimPreset::IDLE:    return "IDLE";
        case SimPreset::CRUISE:  return "CRUISE";
        case SimPreset::ACCEL:   return "ACCEL";
        case SimPreset::FAULT:   return "FAULT";
        default:                 return "UNKNOWN";
    }
}

#endif // ROLE_CAN_SIMULATOR
