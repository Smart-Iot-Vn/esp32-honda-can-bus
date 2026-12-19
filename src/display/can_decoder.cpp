#include "can_decoder.h"

#if defined(ROLE_DISPLAY_NODE) || defined(ROLE_DISPLAY_S3)

#include <cstring>

CanDecoder::CanDecoder()
    : _model{},
      _trackedIds{},
      _trackedCount(0),
      _isoTpActive(false),
      _isoTpBuf{0},
      _isoTpExpectedLen(0),
      _isoTpLen(0),
      _isoTpNextSeq(1),
      _isoTpSourceId(0),
      _isoTpStartMs(0),
      _framesThisWindow(0),
      _fpsWindowStartMs(0),
      _lastRpmUpdateMs(0),
      _lastSpeedUpdateMs(0),
      _lastRunTickMs(0) {
    reset();
}

void CanDecoder::reset() {
    memset(&_model, 0, sizeof(_model));
    _model.readerBusState = CanBusState::STOPPED;
    _model.readerBitrate = static_cast<uint32_t>(CanBitrate::KBPS_500);
    _model.readerMode = CanMode::LISTEN_ONLY;
    _model.telemetry.gear = 0xFF;

    memset(_trackedIds, 0, sizeof(_trackedIds));
    _trackedCount = 0;

    _isoTpActive = false;
    _isoTpExpectedLen = 0;
    _isoTpLen = 0;
    _isoTpNextSeq = 1;
    _isoTpSourceId = 0;
    _isoTpStartMs = 0;

    _framesThisWindow = 0;
    _fpsWindowStartMs = millis();
    _lastRpmUpdateMs = 0;
    _lastSpeedUpdateMs = 0;
    _lastRunTickMs = 0;
}

void CanDecoder::resetTripStats() {
    _model.maxRpm = _model.telemetry.rpm;
    _model.maxSpeed = _model.telemetry.speed;
    _model.maxEct = _model.telemetry.ect;
    _model.hasMaxEct = _model.hasEct;
    if (_model.hasVolt && _model.telemetry.batteryVolt > 1.0f) {
        _model.minVolt = _model.telemetry.batteryVolt;
        _model.maxVolt = _model.telemetry.batteryVolt;
        _model.hasVoltRange = true;
    } else {
        _model.minVolt = 0.0f;
        _model.maxVolt = 0.0f;
        _model.hasVoltRange = false;
    }
    _model.engineRunMs = 0;
    _model.tripKm = 0.0f;
    _lastRunTickMs = millis();
}

const char *CanDecoder::sourceToBadge(TelemetrySource src) {
    switch (src) {
        case TelemetrySource::UDS_HONDA: return "HND";
        case TelemetrySource::OBD2:      return "OBD";
        default:                         return "ECU";
    }
}

void CanDecoder::formatDtcCode(uint8_t b0, uint8_t b1, char outCode[6]) {
    static const char kSysChars[4] = {'P', 'C', 'B', 'U'};
    static const char kHexChars[16] = {
        '0', '1', '2', '3', '4', '5', '6', '7',
        '8', '9', 'A', 'B', 'C', 'D', 'E', 'F'
    };
    outCode[0] = kSysChars[(b0 >> 6) & 0x03];
    outCode[1] = static_cast<char>('0' + ((b0 >> 4) & 0x03));
    outCode[2] = kHexChars[b0 & 0x0F];
    outCode[3] = kHexChars[(b1 >> 4) & 0x0F];
    outCode[4] = kHexChars[b1 & 0x0F];
    outCode[5] = '\0';
}

void CanDecoder::processPacket(const CanPacket &packet, uint32_t espNowDropped) {
    uint32_t now = millis();
    _model.espNowRxCount++;
    _model.espNowDropped = espNowDropped;
    _model.readerBusState = static_cast<CanBusState>(packet.busState);
    _model.readerMode = (packet.flags & CAN_FLAG_LISTEN) ? CanMode::LISTEN_ONLY : CanMode::NORMAL;

    if (packet.type == static_cast<uint8_t>(CanPacketType::HEARTBEAT_STATUS)) {
        if (packet.canId > 0) {
            _model.readerBitrate = packet.canId;
        }
        _model.readerRxCount = packet.seq;
        return;
    }

    if (packet.type == static_cast<uint8_t>(CanPacketType::TELEMETRY_FAST) && packet.dlc >= 8) {
        _model.lastFrameMs = now;
        _model.telemetry.busConnected = 1;
        _model.telemetry.timestampMs = now;
        _model.telemetry.rpm = (static_cast<uint16_t>(packet.data[0]) << 8) | packet.data[1];
        _model.telemetry.speed = packet.data[2];
        _model.telemetry.tps = packet.data[3];
        _model.telemetry.ect = static_cast<int8_t>(static_cast<int16_t>(packet.data[4]) - 40);
        _model.telemetry.iat = static_cast<int8_t>(static_cast<int16_t>(packet.data[5]) - 40);
        _model.telemetry.map = packet.data[6];
        _model.telemetry.batteryVolt = packet.data[7] / 10.0f;
        _model.injectorRaw = static_cast<uint16_t>(packet.canId & 0xFFFFUL);

        _model.hasEct = true;
        _model.hasIat = true;
        _model.hasMap = true;
        _model.hasVolt = true;
        _model.hasInj = true;
        _model.hasDecodedTelemetry = true;
        _model.source = TelemetrySource::UDS_HONDA;

        _lastRpmUpdateMs = now;
        _lastSpeedUpdateMs = now;
        updatePeakStats(now);
        return;
    }

    if (packet.type == static_cast<uint8_t>(CanPacketType::RAW_CAN_FRAME)) {
        CanFrame frame = {};
        if (!HondaCan::frameFromPacket(packet, frame)) {
            return;
        }

        frame.timestampMs = now;
        _model.lastFrameMs = now;
        _model.readerRxCount++;
        _framesThisWindow++;

        trackCanFrame(frame, now);
        decodeCanFrame(frame, now);
    }
}

void CanDecoder::update(uint32_t now) {
    if (static_cast<int32_t>(now - _fpsWindowStartMs) >= 1000) {
        _model.fps = _framesThisWindow;
        _framesThisWindow = 0;
        _fpsWindowStartMs = now;
    }

    // Hủy gói ISO-TP dở dang nếu quá thời gian chờ
    if (_isoTpActive &&
        static_cast<int32_t>(now - _isoTpStartMs) > static_cast<int32_t>(kIsoTpTimeoutMs)) {
        _isoTpActive = false;
    }

    // Cộng dồn thời gian nổ máy khi có RPM > 0
    if (_lastRunTickMs == 0) {
        _lastRunTickMs = now;
    }
    int32_t dtSigned = static_cast<int32_t>(now - _lastRunTickMs);
    uint32_t dt = (dtSigned > 0) ? static_cast<uint32_t>(dtSigned) : 0U;
    _lastRunTickMs = now;
    if (_model.telemetry.busConnected && dt < 2000) {
        if (_model.telemetry.rpm > 0) {
            _model.engineRunMs += dt;
        }
        if (_model.telemetry.speed > 0) {
            _model.tripKm += (static_cast<float>(_model.telemetry.speed) * static_cast<float>(dt)) / 3600000.0f;
        }
    }

    // Tự động đưa tốc độ về 0 nếu quá 3.5s không còn cập nhật tốc độ
    if (_lastSpeedUpdateMs > 0 &&
        static_cast<int32_t>(now - _lastSpeedUpdateMs) > static_cast<int32_t>(kSpeedStaleMs)) {
        _model.telemetry.speed = 0;
    }

    // Tự động đưa RPM & INJ về 0 nếu quá 3.5s không còn frame RPM (tránh kẹt số khi tắt khóa)
    if (_lastRpmUpdateMs > 0 &&
        static_cast<int32_t>(now - _lastRpmUpdateMs) > static_cast<int32_t>(kRpmStaleMs)) {
        _model.telemetry.rpm = 0;
        _model.injectorRaw = 0;
    }

    // Nếu quá 3.5s không có frame CAN mới -> đánh dấu bus chưa có dữ liệu live
    if (_model.lastFrameMs > 0 &&
        static_cast<int32_t>(now - _model.lastFrameMs) > static_cast<int32_t>(kBusStaleMs)) {
        _model.telemetry.busConnected = 0;
    }
}

const CanIdEntry *CanDecoder::getTrackedEntry(size_t index) const {
    if (index >= _trackedCount) {
        return nullptr;
    }
    return &_trackedIds[index];
}

size_t CanDecoder::getMostRecentEntries(const CanIdEntry *outEntries[], size_t maxCount) const {
    if (outEntries == nullptr || maxCount == 0 || _trackedCount == 0) {
        return 0;
    }

    size_t outCount = (_trackedCount < maxCount) ? _trackedCount : maxCount;
    bool used[kMaxTrackedIds] = {false};

    for (size_t slot = 0; slot < outCount; slot++) {
        int bestIdx = -1;
        uint32_t bestTime = 0;
        for (size_t i = 0; i < _trackedCount; i++) {
            if (used[i]) {
                continue;
            }
            if (bestIdx < 0 || static_cast<int32_t>(_trackedIds[i].lastSeenMs - bestTime) > 0) {
                bestIdx = static_cast<int>(i);
                bestTime = _trackedIds[i].lastSeenMs;
            }
        }
        if (bestIdx < 0) {
            break;
        }
        used[bestIdx] = true;
        outEntries[slot] = &_trackedIds[bestIdx];
    }

    return outCount;
}

void CanDecoder::trackCanFrame(const CanFrame &frame, uint32_t now) {
    for (size_t i = 0; i < _trackedCount; i++) {
        if (_trackedIds[i].id == frame.id && _trackedIds[i].extd == frame.extd) {
            _trackedIds[i].dlc = frame.dlc;
            if (frame.dlc > 0) {
                memcpy(_trackedIds[i].data, frame.data, frame.dlc);
            }
            _trackedIds[i].count++;
            _trackedIds[i].lastSeenMs = now;
            return;
        }
    }

    if (_trackedCount < kMaxTrackedIds) {
        CanIdEntry &entry = _trackedIds[_trackedCount++];
        entry.id = frame.id;
        entry.extd = frame.extd;
        entry.dlc = frame.dlc;
        if (frame.dlc > 0) {
            memcpy(entry.data, frame.data, frame.dlc);
        }
        entry.count = 1;
        entry.lastSeenMs = now;
        _model.uniqueIdCount = static_cast<uint8_t>(_trackedCount);
    } else {
        // Thay thế entry cũ nhất nếu vượt quá bảng 32 ID
        size_t oldestIdx = 0;
        for (size_t i = 1; i < kMaxTrackedIds; i++) {
            if (static_cast<int32_t>(_trackedIds[i].lastSeenMs - _trackedIds[oldestIdx].lastSeenMs) < 0) {
                oldestIdx = i;
            }
        }
        CanIdEntry &entry = _trackedIds[oldestIdx];
        entry.id = frame.id;
        entry.extd = frame.extd;
        entry.dlc = frame.dlc;
        if (frame.dlc > 0) {
            memcpy(entry.data, frame.data, frame.dlc);
        }
        entry.count = 1;
        entry.lastSeenMs = now;
    }
}

void CanDecoder::decodeCanFrame(const CanFrame &frame, uint32_t now) {
    _model.telemetry.busConnected = 1;
    _model.telemetry.timestampMs = now;

    bool decoded = false;
    if (handleIsoTpFrame(frame, now)) {
        decoded = true;
    } else if (decodeObd2Response(frame, now)) {
        decoded = true;
    } else if (decodeFreezeFrameResponse(frame, now)) {
        decoded = true;
    } else if (decodeUdsSingleFrame(frame, now)) {
        decoded = true;
    }

    if (decoded) {
        _model.hasDecodedTelemetry = true;
        updatePeakStats(now);
    }
}

bool CanDecoder::handleIsoTpFrame(const CanFrame &frame, uint32_t now) {
    bool isObd11 = (!frame.extd && frame.id >= 0x7E8 && frame.id <= 0x7EF);
    bool isUds29 = (frame.extd && (frame.id & 0xFFFFFF00UL) == 0x18DAF100UL);
    if ((!isObd11 && !isUds29) || frame.dlc < 2) {
        return false;
    }

    uint8_t pciType = (frame.data[0] >> 4) & 0x0F;

    // ISO-TP First Frame (0x1N)
    if (pciType == 0x01 && frame.dlc >= 3) {
        uint16_t totalLen = (static_cast<uint16_t>(frame.data[0] & 0x0F) << 8) | frame.data[1];
        if (totalLen < 3) {
            _isoTpActive = false;
            return false;
        }
        _isoTpActive = true;
        _isoTpSourceId = frame.id;
        _isoTpStartMs = now;
        _isoTpNextSeq = 1;
        _isoTpExpectedLen = (totalLen > kIsoTpBufSize)
                                ? static_cast<uint16_t>(kIsoTpBufSize)
                                : totalLen;

        uint16_t copyNow = (frame.dlc > 2) ? static_cast<uint16_t>(frame.dlc - 2) : 0;
        if (copyNow > _isoTpExpectedLen) {
            copyNow = _isoTpExpectedLen;
        }
        if (copyNow > 0) {
            memcpy(_isoTpBuf, &frame.data[2], copyNow);
        }
        _isoTpLen = copyNow;
        return false;
    }

    // ISO-TP Consecutive Frame (0x2N)
    if (pciType == 0x02 && _isoTpActive && frame.id == _isoTpSourceId) {
        uint8_t seq = frame.data[0] & 0x0F;
        if (seq != _isoTpNextSeq) {
            _isoTpActive = false;
            return false;
        }
        _isoTpNextSeq = (_isoTpNextSeq + 1) & 0x0F;

        uint16_t copyNow = (frame.dlc > 1) ? static_cast<uint16_t>(frame.dlc - 1) : 0;
        if (_isoTpLen + copyNow > _isoTpExpectedLen) {
            copyNow = _isoTpExpectedLen - _isoTpLen;
        }
        if (copyNow > 0) {
            memcpy(_isoTpBuf + _isoTpLen, &frame.data[1], copyNow);
            _isoTpLen += copyNow;
        }

        bool decoded = false;
        // Giải mã lũy tiến cho Honda UDS DID 0x0110
        if (_isoTpLen >= 13 && _isoTpBuf[0] == 0x62) {
            uint16_t did = (static_cast<uint16_t>(_isoTpBuf[1]) << 8) | _isoTpBuf[2];
            if (did == 0x0110) {
                decoded = decodeHondaDid0110(&_isoTpBuf[3], static_cast<uint8_t>(_isoTpLen - 3), now);
            }
        }

        if (_isoTpLen >= _isoTpExpectedLen) {
            _isoTpActive = false;
            if (_isoTpLen >= 2 && (_isoTpBuf[0] == 0x43 || _isoTpBuf[0] == 0x47)) {
                decodeDtcPayload(_isoTpBuf, _isoTpLen, now);
            }
        }
        return decoded;
    }

    return false;
}

bool CanDecoder::decodeHondaDid0110(const uint8_t *data, uint8_t len, uint32_t now) {
    if (data == nullptr || len < 10) {
        return false;
    }

    _model.telemetry.rpm = (static_cast<uint16_t>(data[8]) << 8) | data[9];
    _lastRpmUpdateMs = now;

    if (len >= 11) {
        _model.telemetry.tps = static_cast<uint8_t>((data[10] * 100U) / 255U);
    }
    if (len >= 21) {
        _model.telemetry.ect = static_cast<int8_t>(static_cast<int16_t>(data[20]) - 40);
        _model.hasEct = true;
    }
    if (len >= 25) {
        _model.telemetry.iat = static_cast<int8_t>(static_cast<int16_t>(data[24]) - 40);
        _model.hasIat = true;
    }
    if (len >= 27) {
        _model.telemetry.map = data[26];
        _model.hasMap = true;
    }
    if (len >= 30) {
        _model.telemetry.batteryVolt = data[29] / 10.0f;
        _model.hasVolt = true;
    }
    if (len >= 31) {
        _model.telemetry.speed = data[30];
        _lastSpeedUpdateMs = now;
    }
    if (len >= 34) {
        _model.injectorRaw = (static_cast<uint16_t>(data[32]) << 8) | data[33];
        _model.hasInj = true;
    }

    _model.source = TelemetrySource::UDS_HONDA;
    return true;
}

bool CanDecoder::decodeDtcPayload(const uint8_t *payload, uint16_t len, uint32_t now) {
    if (payload == nullptr || len < 2) {
        return false;
    }

    uint8_t service = payload[0];
    if (service != 0x43 && service != 0x47) {
        return false;
    }

    uint8_t reportedCount = payload[1];
    uint16_t availPairs = (len >= 2) ? ((len - 2) / 2) : 0;
    uint8_t count = (reportedCount < availPairs) ? reportedCount : static_cast<uint8_t>(availPairs);

    _model.dtcChecked = true;
    _model.dtcLastReadMs = now;

    if (service == 0x47) {
        // Pending DTCs: đếm và bổ sung nếu chưa có Stored DTC
        uint8_t validPending = 0;
        for (uint8_t i = 0; i < count; i++) {
            uint8_t b0 = payload[2 + i * 2];
            uint8_t b1 = payload[3 + i * 2];
            if (b0 == 0 && b1 == 0) {
                continue;
            }
            validPending++;
            if (_model.dtcCount < CanDashboardModel::kMaxDtcs) {
                char code[6];
                formatDtcCode(b0, b1, code);
                bool exists = false;
                for (uint8_t j = 0; j < _model.dtcCount; j++) {
                    if (strcmp(_model.dtcCodes[j], code) == 0) {
                        exists = true;
                        break;
                    }
                }
                if (!exists) {
                    memcpy(_model.dtcCodes[_model.dtcCount++], code, 6);
                }
            }
        }
        _model.pendingDtcCount = validPending;
        _model.telemetry.dtcCount = _model.dtcCount;
        return false;
    }

    // Stored DTCs (Service 0x43)
    _model.dtcCount = 0;
    for (uint8_t i = 0; i < count && _model.dtcCount < CanDashboardModel::kMaxDtcs; i++) {
        uint8_t b0 = payload[2 + i * 2];
        uint8_t b1 = payload[3 + i * 2];
        if (b0 == 0 && b1 == 0) {
            continue;
        }
        formatDtcCode(b0, b1, _model.dtcCodes[_model.dtcCount++]);
    }
    _model.telemetry.dtcCount = _model.dtcCount;
    return false;
}

bool CanDecoder::decodeFreezeFrameResponse(const CanFrame &frame, uint32_t now) {
    bool isObd11 = (!frame.extd && frame.id >= 0x7E8 && frame.id <= 0x7EF);
    bool isObd29 = (frame.extd && (frame.id & 0xFFFFFF00UL) == 0x18DAF100UL);
    if ((!isObd11 && !isObd29) || frame.dlc < 5 || (frame.data[0] & 0xF0) != 0x00) {
        return false;
    }

    uint8_t pciLen = frame.data[0] & 0x0F;
    if (pciLen < 4 || frame.data[1] != 0x42) {
        return false;
    }

    uint8_t pid = frame.data[2];
    // frame.data[3] là Freeze Frame number (thường = 0x00)
    uint8_t a = (frame.dlc >= 5) ? frame.data[4] : 0;
    uint8_t b = (frame.dlc >= 6) ? frame.data[5] : 0;

    switch (pid) {
        case 0x02:
            if (pciLen >= 5 && frame.dlc >= 6) {
                formatDtcCode(a, b, _model.freezeFrame.dtc);
                _model.freezeFrame.valid = (a != 0 || b != 0);
                _model.freezeFrame.capturedAtMs = now;
            }
            break;
        case 0x0C:
            if (pciLen >= 5 && frame.dlc >= 6) {
                _model.freezeFrame.rpm = static_cast<uint16_t>(((a * 256U) + b) / 4U);
                _model.freezeFrame.valid = true;
                _model.freezeFrame.capturedAtMs = now;
            }
            break;
        case 0x0D:
            _model.freezeFrame.speed = a;
            _model.freezeFrame.valid = true;
            _model.freezeFrame.capturedAtMs = now;
            break;
        case 0x05:
            _model.freezeFrame.ect = static_cast<int8_t>(static_cast<int16_t>(a) - 40);
            _model.freezeFrame.valid = true;
            _model.freezeFrame.capturedAtMs = now;
            break;
        case 0x11:
            _model.freezeFrame.tps = static_cast<uint8_t>((a * 100U) / 255U);
            _model.freezeFrame.valid = true;
            _model.freezeFrame.capturedAtMs = now;
            break;
        case 0x0B:
            _model.freezeFrame.map = a;
            _model.freezeFrame.valid = true;
            _model.freezeFrame.capturedAtMs = now;
            break;
        default:
            break;
    }
    return false;
}

bool CanDecoder::decodeObd2Response(const CanFrame &frame, uint32_t now) {
    // Hỗ trợ chuẩn OBD-II ISO 15765-4: 11-bit (0x7E8..0x7EF) hoặc 29-bit (0x18DAF1xx)
    bool isObd11 = (!frame.extd && frame.id >= 0x7E8 && frame.id <= 0x7EF);
    bool isObd29 = (frame.extd && (frame.id & 0xFFFFFF00UL) == 0x18DAF100UL);
    if ((!isObd11 && !isObd29) || frame.dlc < 2) {
        return false;
    }

    if ((frame.data[0] & 0xF0) != 0x00) {
        return false;
    }

    uint8_t pciLen = frame.data[0] & 0x0F;
    uint8_t service = frame.data[1];

    // Clear DTCs (Mode 0x04 -> 0x44)
    if (service == 0x44) {
        _model.dtcCount = 0;
        _model.pendingDtcCount = 0;
        _model.telemetry.dtcCount = 0;
        _model.dtcClearedAtMs = now;
        _model.freezeFrame.valid = false;
        return false;
    }

    // Stored / Pending DTCs Single Frame (Mode 0x43 / 0x47)
    if ((service == 0x43 || service == 0x47) && pciLen >= 2 && frame.dlc >= 3) {
        uint8_t copyLen = (pciLen < frame.dlc - 1) ? pciLen : static_cast<uint8_t>(frame.dlc - 1);
        decodeDtcPayload(&frame.data[1], copyLen, now);
        return false;
    }

    if (frame.dlc < 4 || service != 0x41 || pciLen < 3) {
        return false;
    }

    uint8_t pid = frame.data[2];
    uint8_t a = frame.data[3];
    uint8_t b = (frame.dlc >= 5) ? frame.data[4] : 0;

    bool hit = false;
    switch (pid) {
        case 0x04: // Calculated Engine Load (%)
            _model.engineLoad = static_cast<uint8_t>((a * 100U) / 255U);
            _model.hasLoad = true;
            hit = true;
            break;

        case 0x05: // Engine Coolant Temp: A - 40
            _model.telemetry.ect = static_cast<int8_t>(static_cast<int16_t>(a) - 40);
            _model.hasEct = true;
            hit = true;
            break;

        case 0x06: // Short Term Fuel Trim Bank 1 (%)
            _model.stft = ((static_cast<float>(a) - 128.0f) * 100.0f) / 128.0f;
            _model.hasStft = true;
            hit = true;
            break;

        case 0x0B: // Intake MAP (kPa)
            _model.telemetry.map = a;
            _model.hasMap = true;
            hit = true;
            break;

        case 0x0C: // Engine RPM: ((A*256)+B)/4
            if (pciLen >= 4 && frame.dlc >= 5) {
                _model.telemetry.rpm = static_cast<uint16_t>(((a * 256U) + b) / 4U);
                _lastRpmUpdateMs = now;
                hit = true;
            }
            break;

        case 0x0D: // Vehicle Speed (km/h)
            _model.telemetry.speed = a;
            _lastSpeedUpdateMs = now;
            hit = true;
            break;

        case 0x0E: // Ignition Timing Advance (deg before TDC)
            _model.timingAdvance = (a / 2.0f) - 64.0f;
            _model.hasTiming = true;
            hit = true;
            break;

        case 0x0F: // Intake Air Temp: A - 40
            _model.telemetry.iat = static_cast<int8_t>(static_cast<int16_t>(a) - 40);
            _model.hasIat = true;
            hit = true;
            break;

        case 0x11: // Throttle Position (%)
            _model.telemetry.tps = static_cast<uint8_t>((a * 100U) / 255U);
            hit = true;
            break;

        case 0x14: // O2 Sensor 1 Voltage (0.005V per bit)
            _model.o2Voltage = a * 0.005f;
            _model.hasO2 = true;
            hit = true;
            break;

        case 0x42: // Control Module Voltage: ((A*256)+B)/1000.0
            if (pciLen >= 4 && frame.dlc >= 5) {
                _model.telemetry.batteryVolt = ((a * 256U) + b) / 1000.0f;
                _model.hasVolt = true;
                hit = true;
            }
            break;

        default:
            break;
    }

    if (hit && _model.source == TelemetrySource::NONE) {
        _model.source = TelemetrySource::OBD2;
    }
    return hit;
}

bool CanDecoder::decodeUdsSingleFrame(const CanFrame &frame, uint32_t now) {
    bool isUds29 = (frame.extd && (frame.id & 0xFFFFFF00UL) == 0x18DAF100UL);
    if (!isUds29 || frame.dlc < 5 || (frame.data[0] & 0xF0) != 0x00) {
        return false;
    }

    uint8_t sfLen = frame.data[0] & 0x0F;
    if (sfLen < 4 || frame.data[1] != 0x62) {
        return false;
    }

    uint16_t did = (static_cast<uint16_t>(frame.data[2]) << 8) | frame.data[3];
    uint8_t payloadLen = sfLen - 3;
    if (payloadLen > frame.dlc - 4) {
        payloadLen = frame.dlc - 4;
    }
    if (payloadLen == 0) {
        return false;
    }

    uint8_t a = frame.data[4];
    uint8_t b = (payloadLen >= 2) ? frame.data[5] : 0;

    bool hit = false;
    switch (did) {
        case 0xF405:
            _model.telemetry.ect = static_cast<int8_t>(static_cast<int16_t>(a) - 40);
            _model.hasEct = true;
            hit = true;
            break;
        case 0xF40B:
            _model.telemetry.map = a;
            _model.hasMap = true;
            hit = true;
            break;
        case 0xF40C:
            if (payloadLen >= 2) {
                _model.telemetry.rpm = static_cast<uint16_t>(((a * 256U) + b) / 4U);
                _lastRpmUpdateMs = now;
                hit = true;
            }
            break;
        case 0xF40D:
            _model.telemetry.speed = a;
            _lastSpeedUpdateMs = now;
            hit = true;
            break;
        case 0xF40F:
            _model.telemetry.iat = static_cast<int8_t>(static_cast<int16_t>(a) - 40);
            _model.hasIat = true;
            hit = true;
            break;
        case 0xF411:
            _model.telemetry.tps = static_cast<uint8_t>((a * 100U) / 255U);
            hit = true;
            break;
        case 0xF442:
            if (payloadLen >= 2) {
                _model.telemetry.batteryVolt = ((a * 256U) + b) / 1000.0f;
                _model.hasVolt = true;
                hit = true;
            }
            break;
        default:
            break;
    }

    if (hit && _model.source == TelemetrySource::NONE) {
        _model.source = TelemetrySource::UDS_HONDA;
    }
    return hit;
}

void CanDecoder::updatePeakStats(uint32_t now) {
    (void)now;
    if (_model.telemetry.rpm > _model.maxRpm) {
        _model.maxRpm = _model.telemetry.rpm;
    }
    if (_model.telemetry.speed > _model.maxSpeed) {
        _model.maxSpeed = _model.telemetry.speed;
    }
    if (_model.hasEct) {
        if (!_model.hasMaxEct || _model.telemetry.ect > _model.maxEct) {
            _model.maxEct = _model.telemetry.ect;
            _model.hasMaxEct = true;
        }
    }
    if (_model.hasVolt && _model.telemetry.batteryVolt > 1.0f) {
        if (!_model.hasVoltRange) {
            _model.minVolt = _model.telemetry.batteryVolt;
            _model.maxVolt = _model.telemetry.batteryVolt;
            _model.hasVoltRange = true;
        } else {
            if (_model.telemetry.batteryVolt < _model.minVolt) {
                _model.minVolt = _model.telemetry.batteryVolt;
            }
            if (_model.telemetry.batteryVolt > _model.maxVolt) {
                _model.maxVolt = _model.telemetry.batteryVolt;
            }
        }
    }
}

#endif // ROLE_DISPLAY_NODE || ROLE_DISPLAY_S3
