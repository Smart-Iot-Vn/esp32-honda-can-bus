#include "can_oled_dashboard.h"

#if defined(ROLE_DISPLAY_NODE)

#include <cstdio>
#include <cstring>
#include "log.h"

static const char *TAG = "CanOled";

CanOledDashboard::CanOledDashboard(int sdaPin, int sclPin)
    : _sdaPin(sdaPin),
      _sclPin(sclPin),
      _isInitialized(false),
      _page(DashboardPage::LIVE_CAN),
      _autoSwitchPending(true),
      _lastRenderMs(0),
      _lastReinitAttemptMs(0),
      _animTick(0),
      _toastMsg{0},
      _toastUntilMs(0),
      _u8g2(nullptr) {
}

CanOledDashboard::~CanOledDashboard() {
    end();
}

bool CanOledDashboard::probeI2cOled() {
    Wire.begin(_sdaPin, _sclPin);
    Wire.setTimeOut(50);
    Wire.setClock(400000);

    Wire.beginTransmission(kOledI2cAddr);
    return (Wire.endTransmission() == 0);
}

bool CanOledDashboard::begin() {
    end();

    if (!probeI2cOled()) {
        LOG_W(TAG, "Không thấy OLED SSD1306 tại 0x%02X (SDA=%d, SCL=%d). Sẽ tự thử lại.",
              kOledI2cAddr, _sdaPin, _sclPin);
        _lastReinitAttemptMs = millis();
        return false;
    }

    _u8g2 = new U8G2_SSD1306_128X64_NONAME_F_HW_I2C(
        U8G2_R0,
        U8X8_PIN_NONE,
        static_cast<uint8_t>(_sclPin),
        static_cast<uint8_t>(_sdaPin)
    );
    if (_u8g2 == nullptr) {
        LOG_E(TAG, "Không đủ heap cấp phát U8g2!");
        return false;
    }

    if (!_u8g2->begin()) {
        LOG_E(TAG, "U8g2 begin() thất bại!");
        end();
        return false;
    }

    _isInitialized = true;
    showSplash();
    LOG_I(TAG, "Khởi tạo OLED 0.96\" SSD1306 thành công (SDA=%d, SCL=%d).", _sdaPin, _sclPin);
    return true;
}

void CanOledDashboard::end() {
    if (_u8g2 != nullptr) {
        delete _u8g2;
        _u8g2 = nullptr;
    }
    _isInitialized = false;
}

void CanOledDashboard::setPage(DashboardPage page) {
    _autoSwitchPending = false;
    _page = page;
    LOG_I(TAG, "Đổi trang hiển thị OLED -> %s", pageToString(_page));
}

void CanOledDashboard::cyclePage() {
    _autoSwitchPending = false;
    uint8_t nextIdx = (static_cast<uint8_t>(_page) + 1) % kPageCount;
    _page = static_cast<DashboardPage>(nextIdx);
    showToast(pageShortLabel(_page), 750);
    LOG_I(TAG, "BOOT -> Trang %u/%u: %s",
          static_cast<unsigned>(nextIdx + 1),
          static_cast<unsigned>(kPageCount),
          pageToString(_page));
}

void CanOledDashboard::showToast(const char *message, uint32_t durationMs) {
    if (message == nullptr || message[0] == '\0') {
        return;
    }
    strncpy(_toastMsg, message, sizeof(_toastMsg) - 1);
    _toastMsg[sizeof(_toastMsg) - 1] = '\0';
    _toastUntilMs = millis() + durationMs;
}

const char *CanOledDashboard::pageToString(DashboardPage page) {
    switch (page) {
        case DashboardPage::HUD_MAIN:  return "1/4 HUD_MAIN";
        case DashboardPage::SENSORS:   return "2/4 SENSORS";
        case DashboardPage::PEAK_TRIP: return "3/4 PEAK_TRIP";
        case DashboardPage::LIVE_CAN:  return "4/4 LIVE_CAN";
        default:                       return "UNKNOWN";
    }
}

const char *CanOledDashboard::pageShortLabel(DashboardPage page) {
    switch (page) {
        case DashboardPage::HUD_MAIN:  return "1/4: HUD";
        case DashboardPage::SENSORS:   return "2/4: SENSORS";
        case DashboardPage::PEAK_TRIP: return "3/4: PEAK/TRIP";
        case DashboardPage::LIVE_CAN:  return "4/4: CAN LIVE";
        default:                       return "PAGE";
    }
}

void CanOledDashboard::showSplash(const char *title, const char *subtitle) {
    if (!_isInitialized || _u8g2 == nullptr) {
        return;
    }

    _u8g2->clearBuffer();

    // Vùng trên (y = 0..15): tiêu đề cân đối cho cả OLED 1 màu và 2 màu vàng/xanh
    _u8g2->setFont(u8g2_font_6x12_tr);
    int titleW = _u8g2->getStrWidth(title);
    _u8g2->drawStr((128 - titleW) / 2, 11, title);
    _u8g2->drawHLine(0, 15, 128);

    // Vùng chính (y = 16..63)
    _u8g2->drawRFrame(6, 21, 116, 36, 4);
    _u8g2->setFont(u8g2_font_7x14B_tr);
    int subW = _u8g2->getStrWidth(subtitle);
    _u8g2->drawStr((128 - subW) / 2, 39, subtitle);

    _u8g2->setFont(u8g2_font_5x8_tr);
    const char *bootStr = "BOOT: Show More";
    int bootW = _u8g2->getStrWidth(bootStr);
    _u8g2->drawStr((128 - bootW) / 2, 51, bootStr);

    _u8g2->sendBuffer();
}

void CanOledDashboard::update(const CanDecoder &decoder, bool espNowConnected, uint8_t espNowChannel) {
    uint32_t now = millis();

    if (!_isInitialized || _u8g2 == nullptr) {
        if (now - _lastReinitAttemptMs >= kReinitIntervalMs) {
            _lastReinitAttemptMs = now;
            begin();
        }
        return;
    }

    if (now - _lastRenderMs < kRenderIntervalMs) {
        return;
    }
    _lastRenderMs = now;

    if (!espNowConnected) {
        renderWirelessOffline(espNowChannel);
        return;
    }

    const CanDashboardModel &model = decoder.getModel();

    // Tự động chuyển sang HUD chính ngay khi nhận được dữ liệu ECU giải mã đầu tiên
    if (_autoSwitchPending && model.hasDecodedTelemetry) {
        _autoSwitchPending = false;
        _page = DashboardPage::HUD_MAIN;
    }

    switch (_page) {
        case DashboardPage::HUD_MAIN:
            renderHudMain(model);
            break;
        case DashboardPage::SENSORS:
            renderSensorsPage(model);
            break;
        case DashboardPage::PEAK_TRIP:
            renderPeakTripPage(model);
            break;
        case DashboardPage::LIVE_CAN:
        default:
            renderLiveCan(decoder, espNowChannel);
            break;
    }
}

void CanOledDashboard::drawSignalIcon(int x, int y, bool active, bool pulse) {
    // 3 cột sóng tăng dần (cao 3, 6, 9 px), đáy tại y
    if (active) {
        _u8g2->drawBox(x, y - 3, 2, 3);
        _u8g2->drawBox(x + 4, y - 6, 2, 6);
        if (pulse) {
            _u8g2->drawBox(x + 8, y - 9, 2, 9);
        } else {
            _u8g2->drawFrame(x + 8, y - 9, 2, 9);
        }
    } else {
        _u8g2->drawFrame(x, y - 3, 2, 3);
        _u8g2->drawFrame(x + 4, y - 6, 2, 6);
        _u8g2->drawFrame(x + 8, y - 9, 2, 9);
    }
}

void CanOledDashboard::drawHeaderBar(const char *leftText, const char *badgeText, uint32_t fps, bool connected) {
    // Thiết kế chuẩn khung 16px trên cùng (y = 0..15)
    _u8g2->setFont(u8g2_font_6x12_tr);
    _u8g2->drawStr(2, 11, leftText);

    // Pill badge ở giữa (x = 55..79)
    _u8g2->drawRBox(55, 1, 24, 12, 2);
    _u8g2->setDrawColor(0);
    _u8g2->setFont(u8g2_font_5x8_tr);
    int bw = _u8g2->getStrWidth(badgeText);
    int bx = 55 + (24 - bw) / 2;
    _u8g2->drawStr(bx, 10, badgeText);
    _u8g2->setDrawColor(1);

    // Tốc độ gói tin (fps) + cột sóng
    char fpsStr[12];
    snprintf(fpsStr, sizeof(fpsStr), "%3luf", static_cast<unsigned long>(fps));
    _u8g2->drawStr(84, 10, fpsStr);

    bool pulse = connected && ((millis() / 350) % 2 == 0);
    drawSignalIcon(114, 11, connected, pulse);

    _u8g2->drawHLine(0, 15, 128);
}

void CanOledDashboard::drawSensorCell(int x, int y, int w, int h, const char *label, const char *value, bool alert) {
    bool invert = alert && ((millis() / 250) % 2 == 0);
    if (invert) {
        _u8g2->drawRBox(x, y, w, h, 2);
        _u8g2->setDrawColor(0);
    } else {
        _u8g2->drawRFrame(x, y, w, h, 2);
    }

    _u8g2->setFont(u8g2_font_5x8_tr);
    _u8g2->drawStr(x + 3, y + 10, label);

    _u8g2->setFont(u8g2_font_6x12_tr);
    int valW = _u8g2->getStrWidth(value);
    _u8g2->drawStr(x + w - 3 - valW, y + 11, value);

    if (invert) {
        _u8g2->setDrawColor(1);
    }
}

void CanOledDashboard::drawToastOverlay() {
    if (_toastMsg[0] == '\0') {
        return;
    }
    if (static_cast<int32_t>(millis() - _toastUntilMs) >= 0) {
        _toastMsg[0] = '\0';
        return;
    }

    _u8g2->setFont(u8g2_font_5x8_tr);
    int textW = _u8g2->getStrWidth(_toastMsg);
    int boxW = textW + 12;
    if (boxW > 124) {
        boxW = 124;
    }
    int boxX = (128 - boxW) / 2;
    int boxY = 50;

    // Xóa nền dưới pill để chữ sắc nét, không lẫn nét giao diện phía dưới
    _u8g2->setDrawColor(0);
    _u8g2->drawBox(boxX - 1, boxY - 1, boxW + 2, 15);
    _u8g2->setDrawColor(1);

    _u8g2->drawRBox(boxX, boxY, boxW, 13, 3);
    _u8g2->setDrawColor(0);
    _u8g2->drawStr(boxX + (boxW - textW) / 2, boxY + 9, _toastMsg);
    _u8g2->setDrawColor(1);
}

void CanOledDashboard::renderWirelessOffline(uint8_t espNowChannel) {
    _animTick++;
    _u8g2->clearBuffer();

    // Vùng trên (y = 0..15)
    _u8g2->setFont(u8g2_font_6x12_tr);
    const char *hdr = "CAN BUS MONITOR";
    int hdrW = _u8g2->getStrWidth(hdr);
    _u8g2->drawStr((128 - hdrW) / 2, 11, hdr);
    _u8g2->drawHLine(0, 15, 128);

    // Thẻ cảnh báo ở giữa (y = 19..48)
    _u8g2->drawRFrame(4, 19, 120, 29, 4);
    _u8g2->setFont(u8g2_font_7x14B_tr);
    const char *title = "NO WIRELESS";
    int titleW = _u8g2->getStrWidth(title);
    _u8g2->drawStr((128 - titleW) / 2, 34, title);

    char subStr[32];
    snprintf(subStr, sizeof(subStr), "ESP-NOW Ch%u Standby", static_cast<unsigned>(espNowChannel));
    _u8g2->setFont(u8g2_font_5x8_tr);
    int subW = _u8g2->getStrWidth(subStr);
    _u8g2->drawStr((128 - subW) / 2, 44, subStr);

    // Thanh quét động ở đáy (y = 53..61)
    _u8g2->drawStr(4, 60, "Scanning");
    _u8g2->drawRFrame(50, 53, 74, 7, 2);
    int travel = 52;
    int pos = static_cast<int>((_animTick * 4) % (travel * 2));
    if (pos > travel) {
        pos = (travel * 2) - pos;
    }
    _u8g2->drawBox(52 + pos, 55, 18, 3);

    drawToastOverlay();
    _u8g2->sendBuffer();
}

void CanOledDashboard::drawRpmBar(uint16_t rpm) {
    const int kBarY = 1;
    const int kBarH = 10;
    const uint16_t kMaxRpm = 10000;
    const uint16_t kShiftRpm = 8500;

    _u8g2->drawRFrame(0, kBarY, 128, kBarH, 2);

    uint16_t clampedRpm = (rpm > kMaxRpm) ? kMaxRpm : rpm;
    int fillW = static_cast<int>((static_cast<uint32_t>(clampedRpm) * 124U) / kMaxRpm);
    if (clampedRpm > 0 && fillW < 2) {
        fillW = 2;
    }

    if (rpm >= kShiftRpm && (millis() / 100) % 2 == 0) {
        _u8g2->drawRBox(0, kBarY, 128, kBarH, 2);
    } else if (fillW > 0) {
        _u8g2->drawBox(2, kBarY + 2, fillW, kBarH - 4);
    }

    // Vạch chia 2.5k, 5k, 7.5k trong vùng 16px trên cùng
    _u8g2->drawVLine(32, kBarY + kBarH, 3);
    _u8g2->drawVLine(64, kBarY + kBarH, 3);
    _u8g2->drawVLine(96, kBarY + kBarH, 3);
    _u8g2->drawHLine(0, 15, 128);
}

void CanOledDashboard::renderHudMain(const CanDashboardModel &model) {
    const CanTelemetryData &data = model.telemetry;
    _u8g2->clearBuffer();

    // 1. Vùng trên (y = 0..15): Thanh RPM
    drawRpmBar(data.rpm);

    // 2. Nửa trái (x = 0..63, y = 16..51): Tốc độ lớn + KM/H
    char speedStr[8];
    snprintf(speedStr, sizeof(speedStr), "%u", data.speed);
    _u8g2->setFont(u8g2_font_logisoso24_tn);
    int spdW = _u8g2->getStrWidth(speedStr);
    int spdX = (62 - spdW) / 2;
    if (spdX < 2) {
        spdX = 2;
    }
    _u8g2->drawStr(spdX, 42, speedStr);

    _u8g2->setFont(u8g2_font_5x8_tr);
    _u8g2->drawStr(21, 50, "KM/H");

    _u8g2->drawVLine(64, 17, 34);

    // 3. Nửa phải (x = 66..127, y = 16..51): RPM số + thanh TPS
    char rpmStr[12];
    snprintf(rpmStr, sizeof(rpmStr), "%4u", data.rpm);
    _u8g2->setFont(u8g2_font_7x14B_tr);
    _u8g2->drawStr(69, 30, rpmStr);

    _u8g2->setFont(u8g2_font_5x8_tr);
    _u8g2->drawStr(103, 30, "RPM");

    char tpsStr[16];
    snprintf(tpsStr, sizeof(tpsStr), "TPS %2u%%", data.tps);
    _u8g2->drawStr(69, 41, tpsStr);

    _u8g2->drawFrame(69, 43, 56, 6);
    uint8_t clampedTps = (data.tps > 100) ? 100 : data.tps;
    int tpsW = (clampedTps * 52) / 100;
    if (tpsW > 0) {
        _u8g2->drawBox(71, 45, tpsW, 2);
    }

    // 4. Hàng đáy (y = 52..63): ECT, Voltage, chỉ báo trang 1/4, Sóng kết nối
    _u8g2->drawHLine(0, 52, 128);

    char ectStr[16];
    if (!model.hasEct) {
        snprintf(ectStr, sizeof(ectStr), "ECT:--");
    } else if (data.ect > 105 && (millis() / 250) % 2 == 0) {
        snprintf(ectStr, sizeof(ectStr), "!ECT:%dC", data.ect);
    } else {
        snprintf(ectStr, sizeof(ectStr), "ECT:%dC", data.ect);
    }
    _u8g2->setFont(u8g2_font_5x8_tr);
    _u8g2->drawStr(2, 62, ectStr);

    char voltStr[16];
    if (!model.hasVolt) {
        snprintf(voltStr, sizeof(voltStr), "--.-V");
    } else if (data.batteryVolt > 0.1f && data.batteryVolt < 11.8f && (millis() / 250) % 2 == 0) {
        snprintf(voltStr, sizeof(voltStr), "!%.1fV", data.batteryVolt);
    } else {
        snprintf(voltStr, sizeof(voltStr), "%.1fV", data.batteryVolt);
    }
    _u8g2->drawStr(50, 62, voltStr);

    _u8g2->drawStr(91, 62, "1/4");

    bool busLive = (data.busConnected != 0);
    bool pulse = busLive && ((millis() / 250) % 2 == 0);
    drawSignalIcon(114, 62, busLive, pulse);

    drawToastOverlay();
    _u8g2->sendBuffer();
}

void CanOledDashboard::renderSensorsPage(const CanDashboardModel &model) {
    const CanTelemetryData &data = model.telemetry;
    _u8g2->clearBuffer();

    bool busLive = (data.busConnected != 0);
    drawHeaderBar("MORE 2/4", CanDecoder::sourceToBadge(model.source), model.fps, busLive);

    char ectVal[10];
    if (model.hasEct) {
        snprintf(ectVal, sizeof(ectVal), "%dC", data.ect);
    } else {
        snprintf(ectVal, sizeof(ectVal), "--");
    }

    char iatVal[10];
    if (model.hasIat) {
        snprintf(iatVal, sizeof(iatVal), "%dC", data.iat);
    } else {
        snprintf(iatVal, sizeof(iatVal), "--");
    }

    char mapVal[10];
    if (model.hasMap) {
        snprintf(mapVal, sizeof(mapVal), "%uk", static_cast<unsigned>(data.map));
    } else {
        snprintf(mapVal, sizeof(mapVal), "--");
    }

    const char *row2RightLabel = "INJ";
    char row2RightVal[10];
    if (model.hasInj) {
        snprintf(row2RightVal, sizeof(row2RightVal), "%u", static_cast<unsigned>(model.injectorRaw));
    } else if (model.hasLoad) {
        row2RightLabel = "LOD";
        snprintf(row2RightVal, sizeof(row2RightVal), "%u%%", static_cast<unsigned>(model.engineLoad));
    } else if (model.hasTiming) {
        row2RightLabel = "IGN";
        snprintf(row2RightVal, sizeof(row2RightVal), "%.0f", model.timingAdvance);
    } else {
        snprintf(row2RightVal, sizeof(row2RightVal), "--");
    }

    char tpsVal[10];
    if (model.hasDecodedTelemetry) {
        snprintf(tpsVal, sizeof(tpsVal), "%u%%", static_cast<unsigned>(data.tps));
    } else {
        snprintf(tpsVal, sizeof(tpsVal), "--");
    }

    char batVal[10];
    if (model.hasVolt) {
        snprintf(batVal, sizeof(batVal), "%.1fV", data.batteryVolt);
    } else {
        snprintf(batVal, sizeof(batVal), "--.-V");
    }

    bool ectAlert = model.hasEct && (data.ect > 105);
    bool voltAlert = model.hasVolt && (data.batteryVolt > 0.1f && data.batteryVolt < 11.8f);

    drawSensorCell(1,  17, 62, 14, "ECT", ectVal, ectAlert);
    drawSensorCell(65, 17, 62, 14, "IAT", iatVal, false);
    drawSensorCell(1,  33, 62, 14, "MAP", mapVal, false);
    drawSensorCell(65, 33, 62, 14, row2RightLabel, row2RightVal, false);
    drawSensorCell(1,  49, 62, 14, "TPS", tpsVal, false);
    drawSensorCell(65, 49, 62, 14, "BAT", batVal, voltAlert);

    drawToastOverlay();
    _u8g2->sendBuffer();
}

void CanOledDashboard::renderPeakTripPage(const CanDashboardModel &model) {
    _u8g2->clearBuffer();

    bool busLive = (model.telemetry.busConnected != 0);
    drawHeaderBar("PEAK 3/4", "TRP", model.fps, busLive);

    // Thẻ 1: MAX RPM (x = 1..62, y = 17..37)
    _u8g2->drawRFrame(1, 17, 62, 21, 2);
    _u8g2->setFont(u8g2_font_5x8_tr);
    _u8g2->drawStr(5, 25, "MAX RPM");
    char maxRpmStr[10];
    snprintf(maxRpmStr, sizeof(maxRpmStr), "%u", static_cast<unsigned>(model.maxRpm));
    _u8g2->setFont(u8g2_font_7x14B_tr);
    _u8g2->drawStr(5, 36, maxRpmStr);

    // Thẻ 2: MAX SPD (x = 65..126, y = 17..37)
    _u8g2->drawRFrame(65, 17, 62, 21, 2);
    _u8g2->setFont(u8g2_font_5x8_tr);
    _u8g2->drawStr(69, 25, "MAX SPD");
    char maxSpdStr[8];
    snprintf(maxSpdStr, sizeof(maxSpdStr), "%u", static_cast<unsigned>(model.maxSpeed));
    _u8g2->setFont(u8g2_font_7x14B_tr);
    _u8g2->drawStr(69, 36, maxSpdStr);
    _u8g2->setFont(u8g2_font_5x8_tr);
    _u8g2->drawStr(98, 36, "km/h");

    // Hàng giữa (y = 39..51): Peak ECT & Dải điện áp ắc quy Min-Max
    char ectMaxStr[16];
    if (model.hasMaxEct) {
        snprintf(ectMaxStr, sizeof(ectMaxStr), "ECT:%dC", model.maxEct);
    } else {
        snprintf(ectMaxStr, sizeof(ectMaxStr), "ECT:--");
    }
    _u8g2->drawStr(2, 49, ectMaxStr);

    char voltRangeStr[20];
    if (model.hasVoltRange) {
        snprintf(voltRangeStr, sizeof(voltRangeStr), "V:%.1f-%.1f", model.minVolt, model.maxVolt);
    } else {
        snprintf(voltRangeStr, sizeof(voltRangeStr), "V:--.-");
    }
    int vrW = _u8g2->getStrWidth(voltRangeStr);
    _u8g2->drawStr(126 - vrW, 49, voltRangeStr);

    // Hàng đáy (y = 53..63): Thời gian nổ máy & hướng dẫn giữ BOOT để reset
    _u8g2->drawHLine(0, 53, 128);
    uint32_t runSec = model.engineRunMs / 1000UL;
    uint32_t mins = runSec / 60UL;
    uint32_t secs = runSec % 60UL;
    char runStr[16];
    if (mins >= 100) {
        snprintf(runStr, sizeof(runStr), "RUN %luh%02lu",
                 static_cast<unsigned long>(mins / 60UL),
                 static_cast<unsigned long>(mins % 60UL));
    } else {
        snprintf(runStr, sizeof(runStr), "RUN %02lu:%02lu",
                 static_cast<unsigned long>(mins),
                 static_cast<unsigned long>(secs));
    }
    _u8g2->drawStr(2, 62, runStr);

    const char *rstHint = "Hold:Reset";
    int rstW = _u8g2->getStrWidth(rstHint);
    _u8g2->drawStr(126 - rstW, 62, rstHint);

    drawToastOverlay();
    _u8g2->sendBuffer();
}

void CanOledDashboard::renderLiveCan(const CanDecoder &decoder, uint8_t espNowChannel) {
    _animTick++;
    const CanDashboardModel &model = decoder.getModel();
    _u8g2->clearBuffer();

    char leftStr[16];
    snprintf(leftStr, sizeof(leftStr), "CAN %luk",
             static_cast<unsigned long>(model.readerBitrate) / 1000UL);
    const char *modeBadge = (model.readerMode == CanMode::NORMAL) ? "NRM" : "LST";
    drawHeaderBar(leftStr, modeBadge, model.fps, true);

    const CanIdEntry *recent[3] = {nullptr, nullptr, nullptr};
    size_t recentCount = decoder.getMostRecentEntries(recent, 3);

    if (recentCount == 0) {
        // Bố cục thẻ trạng thái sạch sẽ khi đang chờ frame CAN
        _u8g2->drawRFrame(2, 18, 61, 25, 3);
        _u8g2->setFont(u8g2_font_5x8_tr);
        _u8g2->drawStr(6, 27, "TWAI BUS");
        _u8g2->setFont(u8g2_font_6x12_tr);
        _u8g2->drawStr(6, 39, HondaCan::stateToString(model.readerBusState));

        _u8g2->drawRFrame(66, 18, 60, 25, 3);
        _u8g2->setFont(u8g2_font_5x8_tr);
        char chLabel[16];
        snprintf(chLabel, sizeof(chLabel), "LINK CH%u", static_cast<unsigned>(espNowChannel));
        _u8g2->drawStr(70, 27, chLabel);
        _u8g2->setFont(u8g2_font_6x12_tr);
        char rxStr[16];
        snprintf(rxStr, sizeof(rxStr), "RX:%lu", static_cast<unsigned long>(model.readerRxCount));
        _u8g2->drawStr(70, 39, rxStr);

        // Thanh trạng thái chờ ở đáy (y = 46..62)
        _u8g2->drawRFrame(2, 46, 124, 16, 3);
        _u8g2->setFont(u8g2_font_5x8_tr);
        _u8g2->drawStr(7, 57, "Listening 4/4");

        // Thanh trượt nhỏ bên phải
        _u8g2->drawFrame(95, 51, 26, 6);
        int dotX = static_cast<int>((_animTick * 2) % 18);
        _u8g2->drawBox(97 + dotX, 53, 6, 2);
    } else {
        // Dòng tổng hợp IDs, trang 4/4 & tổng gói RX / Drop (y = 17..26)
        _u8g2->setFont(u8g2_font_5x8_tr);
        char idStr[20];
        snprintf(idStr, sizeof(idStr), "IDs:%u 4/4", static_cast<unsigned>(model.uniqueIdCount));
        _u8g2->drawStr(2, 24, idStr);

        char totalStr[24];
        snprintf(totalStr, sizeof(totalStr), "RX:%lu D:%lu",
                 static_cast<unsigned long>(model.readerRxCount),
                 static_cast<unsigned long>(model.espNowDropped));
        int totalW = _u8g2->getStrWidth(totalStr);
        _u8g2->drawStr(126 - totalW, 24, totalStr);
        _u8g2->drawHLine(0, 26, 128);

        // 3 dòng CAN Frame mới nhất (y = 37, 49, 61)
        for (size_t i = 0; i < recentCount; i++) {
            const CanIdEntry *e = recent[i];
            if (e == nullptr) {
                continue;
            }
            int rowY = 37 + static_cast<int>(i) * 12;

            char idHex[12];
            int pillW = 22;
            uint8_t maxShowBytes = 5;
            if (e->extd) {
                snprintf(idHex, sizeof(idHex), "%08lX", static_cast<unsigned long>(e->id));
                pillW = 44;
                maxShowBytes = 3;
            } else {
                snprintf(idHex, sizeof(idHex), "%03lX", static_cast<unsigned long>(e->id & 0x7FFUL));
            }

            _u8g2->drawRBox(2, rowY - 8, pillW, 10, 2);
            _u8g2->setDrawColor(0);
            _u8g2->drawStr(4, rowY, idHex);
            _u8g2->setDrawColor(1);

            char dataLine[28] = {0};
            size_t off = snprintf(dataLine, sizeof(dataLine), "[%u]", e->dlc);
            uint8_t showBytes = (e->dlc > maxShowBytes) ? maxShowBytes : e->dlc;
            for (uint8_t b = 0; b < showBytes && off < sizeof(dataLine) - 4; b++) {
                off += snprintf(dataLine + off, sizeof(dataLine) - off, " %02X", e->data[b]);
            }
            if (e->dlc > maxShowBytes && off < sizeof(dataLine) - 3) {
                snprintf(dataLine + off, sizeof(dataLine) - off, "..");
            }
            _u8g2->drawStr(2 + pillW + 3, rowY, dataLine);
        }
    }

    drawToastOverlay();
    _u8g2->sendBuffer();
}

#endif // ROLE_DISPLAY_NODE
