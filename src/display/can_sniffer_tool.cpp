#include "can_sniffer_tool.h"

#if defined(ROLE_DISPLAY_NODE)

#include <cstdlib>
#include <cstring>
#include "log.h"

static const char *TAG = "CanSniffer";

// Các PID chuẩn OBD-II (Mode 01): RPM, Speed, ECT, TPS, Voltage
static const uint8_t kObd2PollPids[] = { 0x0C, 0x0D, 0x05, 0x11, 0x42 };
static constexpr size_t kObd2PollCount = sizeof(kObd2PollPids) / sizeof(kObd2PollPids[0]);

CanSnifferTool::CanSnifferTool()
    : _espNow(nullptr),
      _decoder(nullptr),
      _dashboard(nullptr),
      _logEnabled(false),
      _filterActive(false),
      _filterId(0),
      _watchActive(false),
      _watchId(0),
      _watchHasBaseline(false),
      _watchLastDlc(0),
      _watchLastData{0},
      _obdPolling(false),
      _obdPidIndex(0),
      _lastObdPollMs(0),
      _txSeq(0) {
}

void CanSnifferTool::begin(EspNowCanService *espNow, CanDecoder *decoder, CanOledDashboard *dashboard) {
    _espNow = espNow;
    _decoder = decoder;
    _dashboard = dashboard;
    LOG_I(TAG, "Sniffer sẵn sàng (gõ 'log on' để xem RAW stream, 'help' để xem lệnh).");
}

void CanSnifferTool::update() {
    uint32_t now = millis();

    // In log tóm tắt 1 giây/lần khi không bật RAW stream (tránh nghẽn UART khi nổ máy 50-70 fps)
    if (!_logEnabled && !_watchActive && _decoder != nullptr) {
        static uint32_t s_lastSummaryMs = 0;
        if (now - s_lastSummaryMs >= 1000) {
            s_lastSummaryMs = now;
            const CanDashboardModel &m = _decoder->getModel();
            if (m.hasDecodedTelemetry) {
                char errSuffix[56] = {0};
                if (_espNow != nullptr &&
                    (_espNow->getPacketsDropped() > 0 ||
                     _espNow->getPacketsAuthFailed() > 0 ||
                     _espNow->getPacketsReplayRejected() > 0 ||
                     _espNow->getPacketsUntrustedMac() > 0)) {
                    snprintf(errSuffix, sizeof(errSuffix), " | ERR(D=%lu A=%lu R=%lu U=%lu)",
                             static_cast<unsigned long>(_espNow->getPacketsDropped()),
                             static_cast<unsigned long>(_espNow->getPacketsAuthFailed()),
                             static_cast<unsigned long>(_espNow->getPacketsReplayRejected()),
                             static_cast<unsigned long>(_espNow->getPacketsUntrustedMac()));
                }
                if (m.telemetry.busConnected) {
                    LOG_I(TAG, "[LIVE %lufps] RPM=%4u | SPD=%3u | TPS=%2u%% | ECT=%dC | IAT=%dC | MAP=%ukPa | BAT=%.1fV | INJ=%u%s",
                          static_cast<unsigned long>(m.fps),
                          static_cast<unsigned>(m.telemetry.rpm),
                          static_cast<unsigned>(m.telemetry.speed),
                          static_cast<unsigned>(m.telemetry.tps),
                          m.telemetry.ect,
                          m.telemetry.iat,
                          static_cast<unsigned>(m.telemetry.map),
                          m.telemetry.batteryVolt,
                          static_cast<unsigned>(m.injectorRaw),
                          errSuffix);
                } else {
                    uint32_t lastFrameAgo = (now >= m.lastFrameMs) ? (now - m.lastFrameMs) : 0U;
                    LOG_W(TAG, "[BUS_GAP] RX=%lu | Drop=%lu | Auth=%lu | Replay=%lu | Untrust=%lu | LastFrame=%lums ago",
                          static_cast<unsigned long>(_espNow ? _espNow->getPacketsReceived() : 0UL),
                          static_cast<unsigned long>(_espNow ? _espNow->getPacketsDropped() : 0UL),
                          static_cast<unsigned long>(_espNow ? _espNow->getPacketsAuthFailed() : 0UL),
                          static_cast<unsigned long>(_espNow ? _espNow->getPacketsReplayRejected() : 0UL),
                          static_cast<unsigned long>(_espNow ? _espNow->getPacketsUntrustedMac() : 0UL),
                          static_cast<unsigned long>(lastFrameAgo));
                }
            }
        }
    }

    if (!_obdPolling || _espNow == nullptr) {
        return;
    }

    if (now - _lastObdPollMs < kObdPollIntervalMs) {
        return;
    }
    _lastObdPollMs = now;

    uint8_t pid = kObd2PollPids[_obdPidIndex];
    _obdPidIndex = (_obdPidIndex + 1) % kObd2PollCount;

    uint8_t reqData[CAN_MAX_DLC] = {0x02, 0x01, pid, 0x00, 0x00, 0x00, 0x00, 0x00};
    sendRawCan(0x7DF, reqData, 8, false);
}

void CanSnifferTool::handlePacket(const CanPacket &packet) {
    if (packet.type == static_cast<uint8_t>(CanPacketType::CMD_ACK)) {
        LOG_I(TAG, "[CMD_ACK] ID=0x%lX -> %s (Bus=%s)",
              static_cast<unsigned long>(packet.canId),
              (packet.dlc > 0) ? "TX OK" : "TX FAIL (Check NORMAL mode)",
              HondaCan::stateToString(static_cast<CanBusState>(packet.busState)));
        return;
    }

    if (packet.type == static_cast<uint8_t>(CanPacketType::HEARTBEAT_STATUS)) {
        static uint32_t s_lastHbLogMs = 0;
        uint32_t now = millis();
        if (now - s_lastHbLogMs >= 2000 && (_decoder == nullptr || _decoder->getModel().fps == 0)) {
            s_lastHbLogMs = now;
            LOG_I(TAG, "[READER HB] Bus=%s | %lu kbps | Mode=%s | ReaderRX=%lu",
                  HondaCan::stateToString(static_cast<CanBusState>(packet.busState)),
                  static_cast<unsigned long>(packet.canId) / 1000UL,
                  (packet.flags & CAN_FLAG_LISTEN) ? "LISTEN" : "NORMAL",
                  static_cast<unsigned long>(packet.seq));
        }
        return;
    }

    if (packet.type != static_cast<uint8_t>(CanPacketType::RAW_CAN_FRAME)) {
        return;
    }

    uint8_t dlc = (packet.dlc > CAN_MAX_DLC) ? CAN_MAX_DLC : packet.dlc;
    bool isExtd = (packet.flags & CAN_FLAG_EXTD) != 0;

    // 1. Chế độ theo dõi biến động byte (watch <hex_id>)
    if (_watchActive && packet.canId == _watchId) {
        bool changed = !_watchHasBaseline || (_watchLastDlc != dlc) ||
                       (memcmp(_watchLastData, packet.data, dlc) != 0);
        if (changed) {
            char line[64] = {0};
            size_t off = 0;
            for (uint8_t i = 0; i < dlc && off < sizeof(line) - 6; i++) {
                bool byteChanged = !_watchHasBaseline || i >= _watchLastDlc || (packet.data[i] != _watchLastData[i]);
                off += snprintf(line + off, sizeof(line) - off, "%s%02X ",
                                byteChanged ? "*" : " ", packet.data[i]);
            }
            LOG_I(TAG, "[WATCH 0x%03lX] DLC=%u | %s",
                  static_cast<unsigned long>(packet.canId), dlc, line);

            _watchHasBaseline = true;
            _watchLastDlc = dlc;
            if (dlc > 0) {
                memcpy(_watchLastData, packet.data, dlc);
            }
        }
        return;
    }

    // 2. Log RAW stream (có hỗ trợ lọc theo ID)
    if (_logEnabled) {
        if (_filterActive && packet.canId != _filterId) {
            return;
        }
        char hexStr[32] = {0};
        size_t off = 0;
        for (uint8_t i = 0; i < dlc && off < sizeof(hexStr) - 4; i++) {
            off += snprintf(hexStr + off, sizeof(hexStr) - off, "%02X ", packet.data[i]);
        }
        LOG_I(TAG, "[RAW #%lu] ID=0x%03lX [%s] DLC=%u | %s",
              static_cast<unsigned long>(packet.seq),
              static_cast<unsigned long>(packet.canId),
              isExtd ? "EXT" : "STD",
              dlc,
              hexStr);
    }
}

void CanSnifferTool::handleSerialCommand(const char *cmd) {
    if (cmd == nullptr || cmd[0] == '\0') {
        return;
    }

    if (strcmp(cmd, "help") == 0) {
        printHelp();
    } else if (strcmp(cmd, "stat") == 0) {
        printStats();
    } else if (strcmp(cmd, "ids") == 0) {
        printTrackedIds();
    } else if (strcmp(cmd, "clear") == 0) {
        if (_decoder != nullptr) {
            _decoder->reset();
        }
        LOG_I(TAG, "Đã xóa bảng thống kê CAN ID.");
    } else if (strcmp(cmd, "reset") == 0) {
        if (_decoder != nullptr) {
            _decoder->resetTripStats();
        }
        if (_dashboard != nullptr) {
            _dashboard->showToast("PEAKS RESET!");
        }
        LOG_I(TAG, "Đã reset Peak & Trip stats.");
    } else if (strcmp(cmd, "page") == 0) {
        if (_dashboard != nullptr) {
            _dashboard->cyclePage();
        }
    } else if (strcmp(cmd, "log on") == 0) {
        _logEnabled = true;
        LOG_I(TAG, "Đã BẬT log RAW CAN stream.");
    } else if (strcmp(cmd, "log off") == 0) {
        _logEnabled = false;
        LOG_I(TAG, "Đã TẮT log RAW CAN stream.");
    } else if (strcmp(cmd, "filter off") == 0) {
        _filterActive = false;
        LOG_I(TAG, "Đã tắt bộ lọc CAN ID.");
    } else if (strncmp(cmd, "filter ", 7) == 0) {
        _filterId = static_cast<uint32_t>(strtoul(cmd + 7, nullptr, 16));
        _filterActive = true;
        LOG_I(TAG, "Đang lọc hiển thị riêng ID=0x%lX.", static_cast<unsigned long>(_filterId));
    } else if (strcmp(cmd, "watch off") == 0) {
        _watchActive = false;
        _watchHasBaseline = false;
        LOG_I(TAG, "Đã tắt chế độ Watch.");
    } else if (strncmp(cmd, "watch ", 6) == 0) {
        _watchId = static_cast<uint32_t>(strtoul(cmd + 6, nullptr, 16));
        _watchActive = true;
        _watchHasBaseline = false;
        LOG_I(TAG, "Đang theo dõi biến động byte (* = đổi) cho ID=0x%lX.",
              static_cast<unsigned long>(_watchId));
    } else if (strcmp(cmd, "obd on") == 0) {
        _obdPolling = true;
        _lastObdPollMs = 0;
        LOG_I(TAG, "Đã BẬT polling OBD-II 0x7DF (yêu cầu Node 1 ở chế độ NORMAL).");
    } else if (strcmp(cmd, "obd off") == 0) {
        _obdPolling = false;
        LOG_I(TAG, "Đã TẮT polling OBD-II.");
    } else if (strncmp(cmd, "tx ", 3) == 0) {
        char copy[64];
        strncpy(copy, cmd + 3, sizeof(copy) - 1);
        copy[sizeof(copy) - 1] = '\0';

        char *tok = strtok(copy, " ");
        if (tok == nullptr) {
            LOG_W(TAG, "Cú pháp: tx <hex_id> [b0 b1 ... b7]");
            return;
        }

        uint32_t canId = static_cast<uint32_t>(strtoul(tok, nullptr, 16));
        bool isExtd = (canId > 0x7FF);
        uint8_t data[CAN_MAX_DLC] = {0};
        uint8_t dlc = 0;
        while ((tok = strtok(nullptr, " ")) != nullptr && dlc < CAN_MAX_DLC) {
            data[dlc++] = static_cast<uint8_t>(strtoul(tok, nullptr, 16));
        }

        sendRawCan(canId, data, dlc, isExtd);
        LOG_I(TAG, "Đã gửi lệnh SEND_RAW_CAN ID=0x%lX DLC=%u tới Node 1.",
              static_cast<unsigned long>(canId), dlc);
    } else {
        LOG_W(TAG, "Không rõ lệnh '%s'. Gõ 'help' để xem danh sách lệnh.", cmd);
    }
}

void CanSnifferTool::printHelp() const {
    LOG_I(TAG, "=== DANH SACH LENH CAN DASHBOARD ===");
    LOG_I(TAG, "  log on | log off      : Bat/tat in frame RAW");
    LOG_I(TAG, "  filter <hex_id|off>   : Loc theo CAN ID (vd: filter 7E8)");
    LOG_I(TAG, "  watch <hex_id|off>    : Theo doi byte thay doi cua 1 ID");
    LOG_I(TAG, "  ids | clear | reset   : Xem / xoa CAN ID / reset Peak-Trip");
    LOG_I(TAG, "  obd on | obd off      : Hoi OBD-II PIDs qua Node 1");
    LOG_I(TAG, "  tx <hex_id> [b0..b7]  : Gui CAN frame qua Node 1");
    LOG_I(TAG, "  page | stat           : Doi trang OLED / xem thong ke");
}

void CanSnifferTool::printStats() const {
    if (_decoder == nullptr || _espNow == nullptr) {
        return;
    }
    const CanDashboardModel &m = _decoder->getModel();
    LOG_I(TAG, "[STAT] Ch%u | Reader=%s %lukbps %s | FPS=%lu | UniqueIDs=%u | RX=%lu | Drop=%lu",
          static_cast<unsigned>(_espNow->getChannel()),
          HondaCan::stateToString(m.readerBusState),
          static_cast<unsigned long>(m.readerBitrate) / 1000UL,
          (m.readerMode == CanMode::NORMAL) ? "NORMAL" : "LISTEN",
          static_cast<unsigned long>(m.fps),
          static_cast<unsigned>(m.uniqueIdCount),
          static_cast<unsigned long>(m.readerRxCount),
          static_cast<unsigned long>(m.espNowDropped));

    if (m.hasDecodedTelemetry) {
        LOG_I(TAG, "[LIVE] Src=%s | RPM=%u (Max %u) | SPD=%u (Max %u) | TPS=%u%% | ECT=%dC (Max %dC) | IAT=%dC | MAP=%ukPa | BAT=%.1fV | INJ=%u",
              CanDecoder::sourceToBadge(m.source),
              static_cast<unsigned>(m.telemetry.rpm),
              static_cast<unsigned>(m.maxRpm),
              static_cast<unsigned>(m.telemetry.speed),
              static_cast<unsigned>(m.maxSpeed),
              static_cast<unsigned>(m.telemetry.tps),
              m.telemetry.ect,
              m.maxEct,
              m.telemetry.iat,
              static_cast<unsigned>(m.telemetry.map),
              m.telemetry.batteryVolt,
              static_cast<unsigned>(m.injectorRaw));
    }
}

void CanSnifferTool::printTrackedIds() const {
    if (_decoder == nullptr) {
        return;
    }
    size_t count = _decoder->getTrackedCount();
    LOG_I(TAG, "=== CAN IDs DA PHAT HIEN (%u) ===", static_cast<unsigned>(count));
    for (size_t i = 0; i < count; i++) {
        const CanIdEntry *e = _decoder->getTrackedEntry(i);
        if (e == nullptr) {
            continue;
        }
        char hexStr[32] = {0};
        size_t off = 0;
        for (uint8_t b = 0; b < e->dlc && off < sizeof(hexStr) - 4; b++) {
            off += snprintf(hexStr + off, sizeof(hexStr) - off, "%02X ", e->data[b]);
        }
        LOG_I(TAG, "  [%2u] ID=0x%03lX (%s) DLC=%u Count=%lu Data=[%s]",
              static_cast<unsigned>(i + 1),
              static_cast<unsigned long>(e->id),
              e->extd ? "EXT" : "STD",
              e->dlc,
              static_cast<unsigned long>(e->count),
              hexStr);
    }
}

void CanSnifferTool::sendRawCan(uint32_t id, const uint8_t *data, uint8_t dlc, bool extd) {
    if (_espNow == nullptr) {
        return;
    }

    CanPacket pkt = {};
    pkt.magic = CAN_PACKET_MAGIC;
    pkt.type = static_cast<uint8_t>(CanPacketType::SEND_RAW_CAN);
    pkt.flags = extd ? CAN_FLAG_EXTD : 0;
    pkt.canId = id;
    pkt.dlc = (dlc > CAN_MAX_DLC) ? CAN_MAX_DLC : dlc;
    if (pkt.dlc > 0 && data != nullptr) {
        memcpy(pkt.data, data, pkt.dlc);
    }
    pkt.seq = ++_txSeq;
    pkt.timestampMs = millis();

    _espNow->sendPacket(pkt);
}

#endif // ROLE_DISPLAY_NODE
