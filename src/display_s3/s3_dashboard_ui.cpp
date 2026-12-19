#include "s3_dashboard_ui.h"

#if defined(ROLE_DISPLAY_S3)

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace {

// Bảng màu Táp-lô TFT RGB565
constexpr uint16_t kColBg       = 0x0000; // Đen sâu
constexpr uint16_t kColTopBar   = 0x0843; // Xanh đen nhẹ
constexpr uint16_t kColPodBg    = 0x0884; // Nền thẻ xanh than đậm
constexpr uint16_t kColPodHdr   = 0x10E6; // Nền nổi
constexpr uint16_t kColBorder   = 0x1A6B; // Viền xanh dương đậm
constexpr uint16_t kColTrack    = 0x18C4; // Rãnh xám xanh
constexpr uint16_t kColDim      = 0x4A69; // Icon tắt
constexpr uint16_t kColTextDim  = 0x8C71; // Chữ phụ xám sáng
constexpr uint16_t kColCyan     = 0x06FF; // Xanh Cyan neon
constexpr uint16_t kColBlue     = 0x1D5F; // Xanh dương
constexpr uint16_t kColGreen    = 0x07E8; // Xanh lá
constexpr uint16_t kColAmber    = 0xFD20; // Cam vàng
constexpr uint16_t kColYellow   = 0xFFE0; // Vàng sáng
constexpr uint16_t kColRed      = 0xF842; // Đỏ cảnh báo
constexpr uint16_t kColRedBg    = 0x3800; // Nền cảnh báo đỏ đậm
constexpr uint16_t kColWhite    = 0xFFFF;

constexpr float kDegToRad = 0.0174532925f;

// Hitboxes ở thanh đáy Dashboard (Mode 1)
constexpr int16_t kDiagPillX = 6,   kDiagPillY = 264, kDiagPillW = 136, kDiagPillH = 50;
constexpr int16_t kBtnFrzX   = 148, kBtnFrzY   = 264, kBtnFrzW   = 62,  kBtnFrzH   = 50;
constexpr int16_t kBtnClrX   = 215, kBtnClrY   = 264, kBtnClrW   = 62,  kBtnClrH   = 50;
constexpr int16_t kBtnInfoX  = 282, kBtnInfoY  = 264, kBtnInfoW  = 62,  kBtnInfoH  = 50;
constexpr int16_t kMoreBtnX  = 350, kMoreBtnY  = 264, kMoreBtnW  = 124, kMoreBtnH  = 50;

// Hitboxes ở thanh đáy các chế độ phụ (Mode 2, 3, 4)
constexpr int16_t kSubBarY      = 274;
constexpr int16_t kSubBarH      = 40;
constexpr int16_t kSubHudX      = 6,   kSubHudW      = 74;
constexpr int16_t kSubAct1X     = 86,  kSubAct1W     = 82;
constexpr int16_t kSubAct2X     = 174, kSubAct2W     = 82;
constexpr int16_t kSubAct3X     = 262, kSubAct3W     = 82;

// Viewport & Panel điều khiển Bản đồ (Mode 2)
constexpr int16_t kMapVx        = 6,   kMapVy        = 34,  kMapVw        = 362, kMapVh = 236;
constexpr int16_t kMapPanelX    = 372, kMapPanelY    = 34,  kMapPanelW    = 102, kMapPanelH = 236;
constexpr int16_t kMapZoomInX   = 376, kMapZoomInY   = 38,  kMapZoomInW   = 45,  kMapZoomH  = 26;
constexpr int16_t kMapZoomOutX  = 425, kMapZoomOutY  = 38,  kMapZoomOutW  = 45;
constexpr int16_t kMapLayerX    = 376, kMapLayerY    = 68,  kMapBtnW      = 94,  kMapBtnH   = 24;
constexpr int16_t kMapCityX     = 376, kMapCityY     = 96;
constexpr int16_t kMapFollowX   = 376, kMapFollowY   = 124;

// Modal chọn tỉnh thành (16 ô: 2 cột x 8 hàng)
constexpr int16_t kCityModalX   = 40,  kCityModalY   = 36,  kCityModalW   = 400, kCityModalH = 248;
constexpr int16_t kCityCloseX   = 370, kCityCloseY   = 41,  kCityCloseW   = 62,  kCityCloseH = 20;
constexpr int16_t kCityCol0X    = 48,  kCityCol1X    = 244, kCityCellW    = 188, kCityCellH  = 24;
constexpr int16_t kCityListY    = 66,  kCityRowStep  = 26;

// Hitbox độ sáng trên thanh top
constexpr int16_t kBrightX = 402, kBrightY = 0, kBrightW = 40, kBrightH = 32;

// Hitboxes Modal thông thường
constexpr int16_t kModalRefreshX = 110, kModalRefreshY = 236, kModalRefreshW = 120, kModalRefreshH = 32;
constexpr int16_t kModalCloseX   = 250, kModalCloseY   = 236, kModalCloseW   = 120, kModalCloseH   = 32;

int floorDiv(int a, int b) {
    int d = a / b;
    int r = a % b;
    if (r != 0 && ((r < 0) != (b < 0))) {
        d--;
    }
    return d;
}

uint8_t computeOutCode(float x, float y, float xmin, float ymin, float xmax, float ymax) {
    uint8_t code = 0;
    if (x < xmin) code |= 1;
    else if (x > xmax) code |= 2;
    if (y < ymin) code |= 4;
    else if (y > ymax) code |= 8;
    return code;
}

bool clipLineToRect(float &x0, float &y0, float &x1, float &y1,
                    int16_t rx, int16_t ry, int16_t rw, int16_t rh) {
    float xmin = static_cast<float>(rx);
    float ymin = static_cast<float>(ry);
    float xmax = static_cast<float>(rx + rw - 1);
    float ymax = static_cast<float>(ry + rh - 1);

    uint8_t c0 = computeOutCode(x0, y0, xmin, ymin, xmax, ymax);
    uint8_t c1 = computeOutCode(x1, y1, xmin, ymin, xmax, ymax);

    for (int iter = 0; iter < 8; iter++) {
        if ((c0 | c1) == 0) {
            return true;
        }
        if ((c0 & c1) != 0) {
            return false;
        }
        uint8_t out = c0 ? c0 : c1;
        float x = 0.0f;
        float y = 0.0f;
        float dx = x1 - x0;
        float dy = y1 - y0;

        if (out & 8) {
            x = (fabsf(dy) > 0.001f) ? (x0 + dx * (ymax - y0) / dy) : x0;
            y = ymax;
        } else if (out & 4) {
            x = (fabsf(dy) > 0.001f) ? (x0 + dx * (ymin - y0) / dy) : x0;
            y = ymin;
        } else if (out & 2) {
            y = (fabsf(dx) > 0.001f) ? (y0 + dy * (xmax - x0) / dx) : y0;
            x = xmax;
        } else {
            y = (fabsf(dx) > 0.001f) ? (y0 + dy * (xmin - x0) / dx) : y0;
            x = xmin;
        }

        if (out == c0) {
            x0 = x;
            y0 = y;
            c0 = computeOutCode(x0, y0, xmin, ymin, xmax, ymax);
        } else {
            x1 = x;
            y1 = y;
            c1 = computeOutCode(x1, y1, xmin, ymin, xmax, ymax);
        }
    }
    return false;
}

} // namespace

S3DashboardUI::S3DashboardUI()
    : _gfx(nullptr),
      _screenMode(S3ScreenMode::DASHBOARD),
      _sweepActive(false),
      _sweepStartMs(0),
      _clearConfirmActive(false),
      _modalMode(S3ModalMode::NONE),
      _dtcDisplayIndex(0),
      _toastMsg{0},
      _toastUntilMs(0),
      _lastBlinkMs(0),
      _blinkState(false) {
}

void S3DashboardUI::begin(Arduino_Canvas *canvas) {
    _gfx = canvas;
    _lastBlinkMs = millis();
    _blinkState = false;
    startBootSweep();
}

void S3DashboardUI::startBootSweep() {
    _sweepStartMs = millis();
    _sweepActive = true;
}

void S3DashboardUI::setScreenMode(S3ScreenMode mode) {
    _screenMode = mode;
    _modalMode = S3ModalMode::NONE;
    _clearConfirmActive = false;
}

void S3DashboardUI::cycleScreenMode() {
    uint8_t next = (static_cast<uint8_t>(_screenMode) + 1U) % kModeCount;
    setScreenMode(static_cast<S3ScreenMode>(next));
}

const char *S3DashboardUI::modeShortName(S3ScreenMode mode) {
    switch (mode) {
        case S3ScreenMode::DASHBOARD: return "HUD";
        case S3ScreenMode::MAP_GPS:   return "MAP";
        case S3ScreenMode::FAULTS:    return "DTC";
        case S3ScreenMode::DEBUG:     return "DBG";
        default:                      return "HUD";
    }
}

void S3DashboardUI::cycleDtcSelection(uint8_t dtcCount) {
    if (dtcCount == 0) {
        _dtcDisplayIndex = 0;
        return;
    }
    _dtcDisplayIndex = (_dtcDisplayIndex + 1) % dtcCount;
}

void S3DashboardUI::showToast(const char *msg, uint32_t durationMs) {
    if (msg == nullptr || msg[0] == '\0') {
        return;
    }
    strncpy(_toastMsg, msg, sizeof(_toastMsg) - 1);
    _toastMsg[sizeof(_toastMsg) - 1] = '\0';
    _toastUntilMs = millis() + durationMs;
}

bool S3DashboardUI::isMapViewportPoint(int16_t x, int16_t y) const {
    return (_screenMode == S3ScreenMode::MAP_GPS) &&
           (_modalMode == S3ModalMode::NONE) &&
           (x >= kMapVx && x < (kMapVx + kMapVw) && y >= kMapVy && y < (kMapVy + kMapVh));
}

int S3DashboardUI::hitTestCityIndex(int16_t x, int16_t y) const {
    if (_modalMode != S3ModalMode::CITY_PICKER) {
        return -1;
    }
    size_t count = S3MapService::getCityCount();
    for (size_t i = 0; i < count; i++) {
        int col = (i < 8) ? 0 : 1;
        int row = static_cast<int>(i % 8);
        int16_t cx = (col == 0) ? kCityCol0X : kCityCol1X;
        int16_t cy = kCityListY + static_cast<int16_t>(row) * kCityRowStep;
        if (x >= cx && x < (cx + kCityCellW) && y >= cy && y < (cy + kCityCellH)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

S3TouchAction S3DashboardUI::hitTest(int16_t x, int16_t y) const {
    if (_modalMode == S3ModalMode::CITY_PICKER) {
        if (x >= kCityCloseX && x < (kCityCloseX + kCityCloseW) &&
            y >= kCityCloseY && y < (kCityCloseY + kCityCloseH)) {
            return S3TouchAction::CLOSE_MODAL_TAP;
        }
        if (hitTestCityIndex(x, y) >= 0) {
            return S3TouchAction::MAP_CITY_SELECT_TAP;
        }
        if (x < kCityModalX || x >= (kCityModalX + kCityModalW) ||
            y < kCityModalY || y >= (kCityModalY + kCityModalH)) {
            return S3TouchAction::CLOSE_MODAL_TAP;
        }
        return S3TouchAction::NONE;
    }

    if (_modalMode != S3ModalMode::NONE) {
        if (_modalMode == S3ModalMode::FREEZE_FRAME &&
            x >= kModalRefreshX && x < (kModalRefreshX + kModalRefreshW) &&
            y >= kModalRefreshY && y < (kModalRefreshY + kModalRefreshH)) {
            return S3TouchAction::REFRESH_FREEZE_TAP;
        }
        if (x >= kModalCloseX && x < (kModalCloseX + kModalCloseW) &&
            y >= kModalCloseY && y < (kModalCloseY + kModalCloseH)) {
            return S3TouchAction::CLOSE_MODAL_TAP;
        }
        if (x < 46 || x >= 434 || y < 34 || y >= 286) {
            return S3TouchAction::CLOSE_MODAL_TAP;
        }
        return S3TouchAction::NONE;
    }

    if (x >= kBrightX && x < (kBrightX + kBrightW) &&
        y >= kBrightY && y < (kBrightY + kBrightH)) {
        return S3TouchAction::BRIGHTNESS_TAP;
    }

    if (_screenMode == S3ScreenMode::DASHBOARD) {
        if (x >= kDiagPillX && x < (kDiagPillX + kDiagPillW) &&
            y >= kDiagPillY && y < (kDiagPillY + kDiagPillH)) {
            return S3TouchAction::DIAG_CARD_TAP;
        }
        if (x >= kBtnFrzX && x < (kBtnFrzX + kBtnFrzW) &&
            y >= kBtnFrzY && y < (kBtnFrzY + kBtnFrzH)) {
            return S3TouchAction::FREEZE_FRAME_TAP;
        }
        if (x >= kBtnClrX && x < (kBtnClrX + kBtnClrW) &&
            y >= kBtnClrY && y < (kBtnClrY + kBtnClrH)) {
            return S3TouchAction::CLEAR_DTC_TAP;
        }
        if (x >= kBtnInfoX && x < (kBtnInfoX + kBtnInfoW) &&
            y >= kBtnInfoY && y < (kBtnInfoY + kBtnInfoH)) {
            return S3TouchAction::INFO_MODAL_TAP;
        }
        if (x >= kMoreBtnX && x < (kMoreBtnX + kMoreBtnW) &&
            y >= kMoreBtnY && y < (kMoreBtnY + kMoreBtnH)) {
            return S3TouchAction::MORE_MODE_TAP;
        }
        return S3TouchAction::NONE;
    }

    // Thanh đáy các chế độ phụ (y = 274..314)
    if (x >= kMoreBtnX && x < (kMoreBtnX + kMoreBtnW) &&
        y >= kSubBarY && y < (kSubBarY + kSubBarH)) {
        return S3TouchAction::MORE_MODE_TAP;
    }
    if (x >= kSubHudX && x < (kSubHudX + kSubHudW) &&
        y >= kSubBarY && y < (kSubBarY + kSubBarH)) {
        return S3TouchAction::HOME_MODE_TAP;
    }

    if (_screenMode == S3ScreenMode::MAP_GPS) {
        if (x >= kMapZoomInX && x < (kMapZoomInX + kMapZoomInW) &&
            y >= kMapZoomInY && y < (kMapZoomInY + kMapZoomH)) {
            return S3TouchAction::MAP_ZOOM_IN_TAP;
        }
        if (x >= kMapZoomOutX && x < (kMapZoomOutX + kMapZoomOutW) &&
            y >= kMapZoomOutY && y < (kMapZoomOutY + kMapZoomH)) {
            return S3TouchAction::MAP_ZOOM_OUT_TAP;
        }
        if (x >= kMapLayerX && x < (kMapLayerX + kMapBtnW) &&
            y >= kMapLayerY && y < (kMapLayerY + kMapBtnH)) {
            return S3TouchAction::MAP_PROVIDER_TAP;
        }
        if (x >= kMapCityX && x < (kMapCityX + kMapBtnW) &&
            y >= kMapCityY && y < (kMapCityY + kMapBtnH)) {
            return S3TouchAction::MAP_CITY_MODAL_TAP;
        }
        if (x >= kMapFollowX && x < (kMapFollowX + kMapBtnW) &&
            y >= kMapFollowY && y < (kMapFollowY + kMapBtnH)) {
            return S3TouchAction::MAP_FOLLOW_GPS_TAP;
        }
        if (x >= kSubAct1X && x < (kSubAct1X + kSubAct1W) &&
            y >= kSubBarY && y < (kSubBarY + kSubBarH)) {
            return S3TouchAction::MAP_RECENTER_TAP;
        }
        if (x >= kSubAct2X && x < (kSubAct2X + kSubAct2W) &&
            y >= kSubBarY && y < (kSubBarY + kSubBarH)) {
            return S3TouchAction::MAP_CLEAR_TRACK_TAP;
        }
        if (x >= kSubAct3X && x < (kSubAct3X + kSubAct3W) &&
            y >= kSubBarY && y < (kSubBarY + kSubBarH)) {
            return S3TouchAction::MAP_WIFI_SYNC_TAP;
        }
    } else if (_screenMode == S3ScreenMode::FAULTS) {
        if (x >= kSubAct1X && x < (kSubAct1X + kSubAct1W) &&
            y >= kSubBarY && y < (kSubBarY + kSubBarH)) {
            return S3TouchAction::FAULT_READ_DTC_TAP;
        }
        if (x >= kSubAct2X && x < (kSubAct2X + kSubAct2W) &&
            y >= kSubBarY && y < (kSubBarY + kSubBarH)) {
            return S3TouchAction::REFRESH_FREEZE_TAP;
        }
        if (x >= kSubAct3X && x < (kSubAct3X + kSubAct3W) &&
            y >= kSubBarY && y < (kSubBarY + kSubBarH)) {
            return S3TouchAction::CLEAR_DTC_TAP;
        }
    } else if (_screenMode == S3ScreenMode::DEBUG) {
        if (x >= kSubAct1X && x < (kSubAct1X + kSubAct1W) &&
            y >= kSubBarY && y < (kSubBarY + kSubBarH)) {
            return S3TouchAction::DEBUG_PAUSE_TAP;
        }
        if (x >= kSubAct2X && x < (kSubAct2X + kSubAct2W) &&
            y >= kSubBarY && y < (kSubBarY + kSubBarH)) {
            return S3TouchAction::DEBUG_CLEAR_TAP;
        }
        if (x >= kSubAct3X && x < (kSubAct3X + kSubAct3W) &&
            y >= kSubBarY && y < (kSubBarY + kSubBarH)) {
            return S3TouchAction::DEBUG_PING_TAP;
        }
    }

    return S3TouchAction::NONE;
}

const char *S3DashboardUI::lookupDtcDescription(const char *code) {
    if (code == nullptr || code[0] == '\0') {
        return "NO FAULT";
    }
    struct DtcEntry {
        const char *code;
        const char *desc;
    };
    static const DtcEntry kTable[] = {
        { "P0107", "MAP Low" },
        { "P0108", "MAP High" },
        { "P0112", "IAT Low" },
        { "P0113", "IAT High" },
        { "P0116", "ECT Perf" },
        { "P0117", "ECT Low" },
        { "P0118", "ECT High" },
        { "P0122", "TPS Low" },
        { "P0123", "TPS High" },
        { "P0131", "O2 Low" },
        { "P0132", "O2 High" },
        { "P0133", "O2 Slow" },
        { "P0134", "O2 Inactive" },
        { "P0135", "O2 Heater" },
        { "P0171", "Too Lean" },
        { "P0172", "Too Rich" },
        { "P0201", "Injector 1" },
        { "P0335", "CKP Sensor" },
        { "P0351", "Coil A" },
        { "P0500", "VSS Speed" },
        { "P0505", "IACV Idle" },
        { "P0562", "Volt Low" },
        { "P0563", "Volt High" },
        { "U0100", "CAN Comm" }
    };
    for (size_t i = 0; i < sizeof(kTable) / sizeof(kTable[0]); i++) {
        if (strcmp(kTable[i].code, code) == 0) {
            return kTable[i].desc;
        }
    }
    return "ECU FAULT";
}

void S3DashboardUI::drawArcSafe(int16_t cx, int16_t cy, int16_t rOuter, int16_t rInner,
                                float startDeg, float endDeg, uint16_t color) {
    if (_gfx == nullptr || endDeg <= startDeg) {
        return;
    }
    if (endDeg <= 360.0f) {
        _gfx->fillArc(cx, cy, rOuter, rInner, startDeg, endDeg, color);
        return;
    }
    if (startDeg < 359.8f) {
        _gfx->fillArc(cx, cy, rOuter, rInner, startDeg, 359.8f, color);
    }
    float remEnd = endDeg - 360.0f;
    float remStart = (startDeg >= 360.0f) ? (startDeg - 360.0f) : 0.1f;
    if (remEnd > remStart) {
        _gfx->fillArc(cx, cy, rOuter, rInner, remStart, remEnd, color);
    }
}

void S3DashboardUI::drawChamferBox(int16_t x, int16_t y, int16_t w, int16_t h,
                                   int16_t cutTopLeft, int16_t cutTopRight,
                                   int16_t cutBotLeft, int16_t cutBotRight,
                                   uint16_t fillCol, uint16_t borderCol) {
    _gfx->fillRoundRect(x, y, w, h, 4, fillCol);

    if (cutTopLeft > 0) {
        _gfx->fillTriangle(x, y, x + cutTopLeft, y, x, y + cutTopLeft, kColBg);
    }
    if (cutTopRight > 0) {
        _gfx->fillTriangle(x + w - 1, y, x + w - 1 - cutTopRight, y, x + w - 1, y + cutTopRight, kColBg);
    }
    if (cutBotLeft > 0) {
        _gfx->fillTriangle(x, y + h - 1, x + cutBotLeft, y + h - 1, x, y + h - 1 - cutBotLeft, kColBg);
    }
    if (cutBotRight > 0) {
        _gfx->fillTriangle(x + w - 1, y + h - 1, x + w - 1 - cutBotRight, y + h - 1, x + w - 1, y + h - 1 - cutBotRight, kColBg);
    }

    int16_t x0 = x + cutTopLeft;
    int16_t x1 = x + w - 1 - cutTopRight;
    int16_t y1 = y + cutTopRight;
    int16_t y2 = y + h - 1 - cutBotRight;
    int16_t x2 = x + w - 1 - cutBotRight;
    int16_t x3 = x + cutBotLeft;
    int16_t y3 = y + h - 1 - cutBotLeft;
    int16_t y0 = y + cutTopLeft;

    _gfx->drawLine(x0, y, x1, y, borderCol);
    _gfx->drawLine(x1, y, x + w - 1, y1, borderCol);
    _gfx->drawLine(x + w - 1, y1, x + w - 1, y2, borderCol);
    _gfx->drawLine(x + w - 1, y2, x2, y + h - 1, borderCol);
    _gfx->drawLine(x2, y + h - 1, x3, y + h - 1, borderCol);
    _gfx->drawLine(x3, y + h - 1, x, y3, borderCol);
    _gfx->drawLine(x, y3, x, y0, borderCol);
    _gfx->drawLine(x, y0, x0, y, borderCol);
}

// =============================================================================
// Vector Icons
// =============================================================================

void S3DashboardUI::drawIconSignal(int16_t x, int16_t y, bool active, bool pulse) {
    for (int i = 0; i < 4; i++) {
        int16_t bh = 3 + i * 3;
        int16_t bx = x + i * 4;
        int16_t by = y + (12 - bh);
        if (active) {
            uint16_t c = (i == 3 && !pulse) ? kColTrack : kColGreen;
            _gfx->fillRect(bx, by, 3, bh, c);
        } else {
            _gfx->drawRect(bx, by, 3, bh, kColRed);
        }
    }
}

void S3DashboardUI::drawIconGps(int16_t x, int16_t y, uint16_t color) {
    _gfx->drawLine(x + 2, y + 10, x + 10, y + 2, color);
    _gfx->drawRect(x + 4, y + 4, 4, 4, color);
    _gfx->drawLine(x + 1, y + 7, x + 5, y + 3, color);
    _gfx->drawLine(x + 7, y + 11, x + 11, y + 7, color);
    _gfx->drawPixel(x + 11, y + 1, color);
    _gfx->drawPixel(x + 12, y + 2, color);
    _gfx->drawPixel(x + 10, y + 0, color);
}

void S3DashboardUI::drawIconTurnArrow(int16_t x, int16_t y, bool isRight, uint16_t color) {
    if (isRight) {
        _gfx->fillRect(x, y + 5, 10, 6, color);
        _gfx->fillTriangle(x + 19, y + 8, x + 9, y, x + 9, y + 16, color);
    } else {
        _gfx->fillTriangle(x, y + 8, x + 10, y, x + 10, y + 16, color);
        _gfx->fillRect(x + 10, y + 5, 10, 6, color);
    }
}

void S3DashboardUI::drawIconHeadlight(int16_t x, int16_t y, uint16_t color) {
    _gfx->drawCircle(x + 6, y + 6, 5, color);
    _gfx->fillRect(x + 6, y + 1, 5, 11, kColTopBar);
    _gfx->drawFastVLine(x + 7, y + 1, 11, color);
    _gfx->drawFastHLine(x + 10, y + 2, 5, color);
    _gfx->drawFastHLine(x + 10, y + 6, 5, color);
    _gfx->drawFastHLine(x + 10, y + 10, 5, color);
}

void S3DashboardUI::drawIconEngine(int16_t x, int16_t y, uint16_t color) {
    _gfx->drawRect(x + 3, y + 4, 14, 9, color);
    _gfx->drawRect(x + 4, y + 5, 12, 7, color);
    _gfx->fillRect(x + 6, y + 1, 8, 3, color);
    _gfx->drawFastVLine(x + 1, y + 6, 5, color);
    _gfx->drawFastVLine(x + 18, y + 5, 7, color);
    _gfx->drawFastHLine(x + 6, y + 14, 8, color);
}

void S3DashboardUI::drawIconMiniGauge(int16_t x, int16_t y, uint16_t color) {
    _gfx->drawCircle(x + 9, y + 9, 8, color);
    _gfx->fillRect(x + 1, y + 12, 17, 6, kColPodBg);
    _gfx->drawLine(x + 9, y + 10, x + 14, y + 4, kColWhite);
    _gfx->fillCircle(x + 9, y + 10, 2, color);
}

void S3DashboardUI::drawIconThrottle(int16_t x, int16_t y, uint16_t color) {
    _gfx->drawCircle(x + 7, y + 7, 6, color);
    _gfx->drawLine(x + 3, y + 10, x + 11, y + 4, color);
    _gfx->fillCircle(x + 7, y + 7, 1, color);
}

void S3DashboardUI::drawIconTemp(int16_t x, int16_t y, uint16_t color) {
    _gfx->drawFastVLine(x + 6, y + 1, 8, color);
    _gfx->drawFastVLine(x + 8, y + 1, 8, color);
    _gfx->fillCircle(x + 7, y + 10, 3, color);
    _gfx->drawFastHLine(x + 10, y + 3, 3, color);
    _gfx->drawFastHLine(x + 10, y + 6, 3, color);
    _gfx->drawFastHLine(x + 2, y + 14, 11, color);
}

void S3DashboardUI::drawIconBattery(int16_t x, int16_t y, uint16_t color) {
    _gfx->drawRect(x + 1, y + 3, 14, 9, color);
    _gfx->fillRect(x + 3, y + 1, 3, 2, color);
    _gfx->fillRect(x + 10, y + 1, 3, 2, color);
    _gfx->drawFastHLine(x + 3, y + 7, 3, color);
    _gfx->drawFastHLine(x + 10, y + 7, 3, color);
    _gfx->drawFastVLine(x + 11, y + 6, 3, color);
}

void S3DashboardUI::drawIconInjector(int16_t x, int16_t y, uint16_t color) {
    _gfx->fillRect(x + 5, y + 1, 4, 5, color);
    _gfx->drawRect(x + 4, y + 5, 6, 4, color);
    _gfx->drawLine(x + 7, y + 9, x + 4, y + 13, color);
    _gfx->drawLine(x + 7, y + 9, x + 7, y + 13, color);
    _gfx->drawLine(x + 7, y + 9, x + 10, y + 13, color);
}

void S3DashboardUI::drawIconSpark(int16_t x, int16_t y, uint16_t color) {
    _gfx->drawLine(x + 8, y + 1, x + 4, y + 7, color);
    _gfx->drawLine(x + 4, y + 7, x + 9, y + 7, color);
    _gfx->drawLine(x + 9, y + 7, x + 5, y + 13, color);
}

void S3DashboardUI::drawIconSliders(int16_t x, int16_t y, uint16_t color) {
    for (int i = 0; i < 3; i++) {
        int16_t lx = x + 3 + i * 4;
        _gfx->drawFastVLine(lx, y + 1, 12, color);
        int16_t knobY = y + ((i == 1) ? 4 : ((i == 0) ? 8 : 6));
        _gfx->fillRect(lx - 1, knobY, 3, 3, kColWhite);
    }
}

void S3DashboardUI::drawIconO2(int16_t x, int16_t y, uint16_t color) {
    _gfx->drawCircle(x + 7, y + 7, 6, color);
    _gfx->setTextSize(1);
    _gfx->setTextColor(color);
    _gfx->setCursor(x + 4, y + 4);
    _gfx->print("O");
}

void S3DashboardUI::drawIconFuel(int16_t x, int16_t y, uint16_t color) {
    _gfx->drawRect(x + 2, y + 2, 8, 11, color);
    _gfx->fillRect(x + 4, y + 4, 4, 3, color);
    _gfx->drawFastVLine(x + 12, y + 4, 7, color);
    _gfx->drawFastHLine(x + 10, y + 11, 2, color);
    _gfx->drawLine(x + 10, y + 3, x + 12, y + 4, color);
}

void S3DashboardUI::drawIconMoto(int16_t x, int16_t y, uint16_t color) {
    _gfx->drawCircle(x + 5, y + 10, 4, color);
    _gfx->drawCircle(x + 21, y + 10, 4, color);
    _gfx->drawLine(x + 5, y + 10, x + 12, y + 4, color);
    _gfx->drawLine(x + 12, y + 4, x + 18, y + 4, color);
    _gfx->drawLine(x + 18, y + 4, x + 21, y + 10, color);
    _gfx->drawLine(x + 17, y + 1, x + 18, y + 4, color);
    _gfx->drawFastHLine(x + 8, y + 6, 8, color);
}

void S3DashboardUI::drawIconCheckEngine(int16_t x, int16_t y, uint16_t color) {
    _gfx->drawRect(x + 3, y + 4, 9, 7, color);
    _gfx->fillRect(x + 5, y + 2, 5, 2, color);
    _gfx->drawFastVLine(x + 1, y + 5, 5, color);
    _gfx->drawFastVLine(x + 13, y + 4, 7, color);
    _gfx->drawFastHLine(x + 5, y + 11, 5, color);
}

void S3DashboardUI::drawIconWarning(int16_t x, int16_t y, uint16_t color) {
    _gfx->drawTriangle(x + 8, y + 1, x + 1, y + 14, x + 15, y + 14, color);
    _gfx->drawFastVLine(x + 8, y + 5, 5, color);
    _gfx->drawPixel(x + 8, y + 12, color);
}

void S3DashboardUI::drawIconSun(int16_t x, int16_t y, uint16_t color) {
    _gfx->fillCircle(x + 6, y + 6, 3, color);
    _gfx->drawFastVLine(x + 6, y, 2, color);
    _gfx->drawFastVLine(x + 6, y + 11, 2, color);
    _gfx->drawFastHLine(x, y + 6, 2, color);
    _gfx->drawFastHLine(x + 11, y + 6, 2, color);
}

void S3DashboardUI::drawIconTrash(int16_t x, int16_t y, uint16_t color) {
    _gfx->drawFastHLine(x + 2, y + 3, 10, color);
    _gfx->fillRect(x + 5, y + 1, 4, 2, color);
    _gfx->drawRect(x + 3, y + 4, 8, 9, color);
    _gfx->drawFastVLine(x + 6, y + 6, 5, color);
    _gfx->drawFastVLine(x + 8, y + 6, 5, color);
}

void S3DashboardUI::drawIconDoc(int16_t x, int16_t y, uint16_t color) {
    _gfx->drawRect(x + 2, y + 1, 10, 12, color);
    _gfx->drawFastHLine(x + 4, y + 4, 6, color);
    _gfx->drawFastHLine(x + 4, y + 7, 6, color);
    _gfx->drawFastHLine(x + 4, y + 10, 4, color);
}

void S3DashboardUI::drawIconInfo(int16_t x, int16_t y, uint16_t color) {
    _gfx->drawCircle(x + 7, y + 7, 6, color);
    _gfx->drawFastVLine(x + 7, y + 6, 5, color);
    _gfx->drawPixel(x + 7, y + 4, color);
}

void S3DashboardUI::drawIconGrid(int16_t x, int16_t y, uint16_t color) {
    _gfx->fillRect(x, y, 5, 5, color);
    _gfx->fillRect(x + 7, y, 5, 5, color);
    _gfx->fillRect(x, y + 7, 5, 5, color);
    _gfx->drawRect(x + 7, y + 7, 5, 5, color);
}

// =============================================================================
// Render chính
// =============================================================================

void S3DashboardUI::render(const CanDashboardModel &model,
                           const S3GpsService &gps,
                           S3MapService &mapService,
                           const S3MapWifiSync &wifiSync,
                           const S3DebugViewData &debugData,
                           bool espNowConnected,
                           uint8_t espNowChannel,
                           uint32_t lastEspNowRxMs) {
    if (_gfx == nullptr) {
        return;
    }

    uint32_t now = millis();
    if (now - _lastBlinkMs >= 450) {
        _lastBlinkMs = now;
        _blinkState = !_blinkState;
    }

    CanDashboardModel sweepModel = model;
    const CanDashboardModel *activeModel = &model;
    bool effectiveEspNow = espNowConnected;

    if (_sweepActive && _screenMode == S3ScreenMode::DASHBOARD) {
        constexpr uint32_t kSweepUpMs   = 700;
        constexpr uint32_t kSweepHoldMs = 200;
        constexpr uint32_t kSweepDownMs = 700;
        constexpr uint32_t kTotalMs     = kSweepUpMs + kSweepHoldMs + kSweepDownMs;

        uint32_t elapsed = now - _sweepStartMs;
        if (elapsed >= kTotalMs) {
            _sweepActive = false;
        } else {
            float ratio = 0.0f;
            if (elapsed < kSweepUpMs) {
                float p = static_cast<float>(elapsed) / static_cast<float>(kSweepUpMs);
                ratio = 1.0f - (1.0f - p) * (1.0f - p);
            } else if (elapsed < kSweepUpMs + kSweepHoldMs) {
                ratio = 1.0f;
            } else {
                float p = static_cast<float>(elapsed - (kSweepUpMs + kSweepHoldMs)) / static_cast<float>(kSweepDownMs);
                ratio = 1.0f - (p * p * (3.0f - 2.0f * p));
            }

            sweepModel.hasDecodedTelemetry = true;
            sweepModel.telemetry.busConnected = 1;
            sweepModel.hasEct = true;
            sweepModel.hasIat = true;
            sweepModel.hasMap = true;
            sweepModel.hasVolt = true;
            sweepModel.hasInj = true;
            sweepModel.hasLoad = true;
            sweepModel.hasTiming = true;
            sweepModel.hasStft = true;
            sweepModel.hasO2 = true;
            sweepModel.hasFuel = true;
            sweepModel.hasTurnSignals = true;
            sweepModel.dtcChecked = true;
            sweepModel.dtcCount = 0;

            sweepModel.telemetry.rpm = static_cast<uint16_t>(lroundf(10000.0f * ratio));
            sweepModel.telemetry.speed = static_cast<uint8_t>(lroundf(199.0f * ratio));
            sweepModel.engineLoad = static_cast<uint8_t>(lroundf(100.0f * ratio));
            sweepModel.telemetry.ect = static_cast<int8_t>(lroundf(120.0f * ratio));
            sweepModel.telemetry.tps = static_cast<uint8_t>(lroundf(100.0f * ratio));
            sweepModel.telemetry.map = static_cast<uint16_t>(lroundf(100.0f * ratio));
            sweepModel.telemetry.iat = static_cast<int8_t>(lroundf(60.0f * ratio));
            sweepModel.injectorRaw = static_cast<uint16_t>(lroundf(2500.0f * ratio));
            sweepModel.timingAdvance = 45.0f * ratio;
            sweepModel.stft = 15.0f * ratio;
            sweepModel.o2Voltage = 1.00f * ratio;
            sweepModel.telemetry.batteryVolt = 14.5f * ratio;
            sweepModel.fuelLevel = static_cast<uint8_t>(lroundf(100.0f * ratio));
            sweepModel.turnLeft = (ratio > 0.25f);
            sweepModel.turnRight = (ratio > 0.25f);
            sweepModel.maxRpm = sweepModel.telemetry.rpm;
            sweepModel.maxSpeed = sweepModel.telemetry.speed;
            sweepModel.tripKm = 99.9f * ratio;

            activeModel = &sweepModel;
            effectiveEspNow = true;
        }
    } else {
        _sweepActive = false;
    }

    bool offline = (!effectiveEspNow || activeModel->telemetry.busConnected == 0) && !_sweepActive;
    const S3GpsData &gpsData = gps.getData();

    _gfx->fillScreen(kColBg);

    if (_screenMode == S3ScreenMode::MAP_GPS) {
        // Vẽ các tile Slippy Map trước, sau đó che viền và vẽ Top Bar / Control Panel / Bottom Bar lên trên
        drawMapTilesAndRoute(gps, mapService, wifiSync, _blinkState);
        drawTopTelltaleBar(*activeModel, gpsData, effectiveEspNow, espNowChannel, _blinkState);
        drawMapControlPanel(*activeModel, gpsData, mapService, offline);
        drawSubPageBottomBar(debugData, wifiSync);
    } else {
        drawTopTelltaleBar(*activeModel, gpsData, effectiveEspNow, espNowChannel, _blinkState);

        switch (_screenMode) {
            case S3ScreenMode::DASHBOARD:
                drawLeftWing(*activeModel, offline);
                drawCenterArch(*activeModel, effectiveEspNow, espNowChannel, lastEspNowRxMs, _blinkState);
                drawRightWing(*activeModel, offline);
                drawSensorStrip(*activeModel, offline);
                drawDashboardBottomStrip(*activeModel, _blinkState);
                break;

            case S3ScreenMode::FAULTS:
                drawFaultsScreen(*activeModel, effectiveEspNow, espNowChannel, lastEspNowRxMs, _blinkState);
                drawSubPageBottomBar(debugData, wifiSync);
                break;

            case S3ScreenMode::DEBUG:
                drawDebugScreen(*activeModel, gpsData, debugData, offline);
                drawSubPageBottomBar(debugData, wifiSync);
                break;

            default:
                break;
        }
    }

    if (!_sweepActive) {
        if (_modalMode == S3ModalMode::FREEZE_FRAME) {
            drawFreezeModal(*activeModel);
        } else if (_modalMode == S3ModalMode::SYSTEM_INFO) {
            drawInfoModal(*activeModel, gpsData, mapService, effectiveEspNow, espNowChannel, lastEspNowRxMs);
        } else if (_modalMode == S3ModalMode::CITY_PICKER) {
            drawCityPickerModal(mapService);
        }
    }
    drawToastOverlay();
}

void S3DashboardUI::drawTopTelltaleBar(const CanDashboardModel &model, const S3GpsData &gps,
                                       bool espNowConnected, uint8_t espNowChannel, bool blink) {
    _gfx->fillRect(0, 0, TFT_UI_WIDTH, 30, kColTopBar);
    _gfx->drawFastHLine(0, 30, 178, kColBorder);
    _gfx->drawLine(178, 30, 190, 24, kColBorder);
    _gfx->drawFastHLine(190, 24, 100, kColBorder);
    _gfx->drawLine(290, 24, 302, 30, kColBorder);
    _gfx->drawFastHLine(302, 30, 178, kColBorder);

    uint16_t leftTurnCol = (!model.hasTurnSignals) ? kColDim
                         : (model.turnLeft && blink) ? kColGreen : kColBorder;
    drawIconTurnArrow(12, 7, false, leftTurnCol);
    drawIconHeadlight(44, 9, _sweepActive ? kColGreen : kColDim);
    drawIconSignal(72, 9, espNowConnected, blink);

    _gfx->setTextSize(1);
    _gfx->setTextColor(espNowConnected ? kColCyan : kColRed);
    _gfx->setCursor(92, 12);
    _gfx->printf("CH%u", static_cast<unsigned>(espNowChannel));

    _gfx->setTextColor(kColTextDim);
    _gfx->setCursor(124, 12);
    _gfx->printf("%u/4 %s", static_cast<unsigned>(static_cast<uint8_t>(_screenMode) + 1U), modeShortName(_screenMode));

    uint32_t runSec = model.engineRunMs / 1000UL;
    uint32_t mins = runSec / 60UL;
    uint32_t secs = runSec % 60UL;
    _gfx->setTextSize(2);
    _gfx->setTextColor(_sweepActive ? kColCyan : kColWhite);
    _gfx->setCursor(210, 5);
    _gfx->printf("%02lu:%02lu", static_cast<unsigned long>(mins), static_cast<unsigned long>(secs));

    uint16_t gpsCol = !gps.connected ? kColRed
                    : (gps.hasFix ? kColGreen : (blink ? kColAmber : kColDim));
    drawIconGps(305, 8, gpsCol);
    _gfx->setTextSize(1);
    _gfx->setTextColor(gpsCol);
    _gfx->setCursor(322, 11);
    if (!gps.connected) {
        _gfx->print("GPS-");
    } else if (!gps.hasFix) {
        _gfx->printf("%u*", static_cast<unsigned>(gps.satellites));
    } else {
        _gfx->printf("%uS", static_cast<unsigned>(gps.satellites));
    }

    const char *linkTxt = !espNowConnected ? "OFF"
                        : (model.telemetry.busConnected ? "CAN" : "WAIT");
    uint16_t linkCol = !espNowConnected ? kColRed
                     : (model.telemetry.busConnected ? kColGreen : kColAmber);
    _gfx->fillCircle(362, 15, 4, linkCol);
    _gfx->setTextColor(linkCol);
    _gfx->setCursor(371, 11);
    _gfx->print(linkTxt);

    drawIconSun(415, 9, kColCyan);

    uint16_t rightTurnCol = (!model.hasTurnSignals) ? kColDim
                          : (model.turnRight && blink) ? kColGreen : kColBorder;
    drawIconTurnArrow(448, 7, true, rightTurnCol);
}

void S3DashboardUI::drawLeftWing(const CanDashboardModel &model, bool offline) {
    drawChamferBox(6, 36, 120, 154, 0, 14, 0, 14, kColPodBg, offline ? kColBorder : kColBlue);

    drawIconEngine(12, 49, offline ? kColDim : kColAmber);
    _gfx->setTextSize(1);
    _gfx->setTextColor(kColTextDim);
    _gfx->setCursor(38, 43);
    _gfx->print("RPM");
    _gfx->setTextSize(2);
    _gfx->setTextColor(offline ? kColDim : (model.telemetry.rpm >= 8500 ? kColRed : kColWhite));
    _gfx->setCursor(38, 56);
    if (offline) {
        _gfx->print("----");
    } else {
        _gfx->printf("%4u", static_cast<unsigned>(model.telemetry.rpm));
    }

    _gfx->drawFastHLine(14, 86, 102, kColBorder);

    drawIconMiniGauge(12, 98, offline ? kColDim : kColCyan);
    _gfx->setTextSize(1);
    _gfx->setTextColor(kColTextDim);
    _gfx->setCursor(38, 94);
    _gfx->print("Load");
    _gfx->setTextSize(2);
    _gfx->setTextColor((offline || !model.hasLoad) ? kColDim : kColWhite);
    _gfx->setCursor(38, 107);
    if (!offline && model.hasLoad) {
        _gfx->printf("%u%%", static_cast<unsigned>(model.engineLoad));
    } else {
        _gfx->print("--%");
    }

    _gfx->drawFastHLine(14, 136, 102, kColBorder);

    uint16_t ectCol = (offline || !model.hasEct) ? kColDim
                    : (model.telemetry.ect > 105) ? kColRed
                    : (model.telemetry.ect >= 60) ? kColCyan : kColBlue;
    drawIconTemp(14, 150, ectCol);
    _gfx->setTextSize(1);
    _gfx->setTextColor(kColTextDim);
    _gfx->setCursor(38, 144);
    _gfx->print("Coolant");
    _gfx->setTextSize(2);
    _gfx->setTextColor((offline || !model.hasEct) ? kColDim : ectCol);
    _gfx->setCursor(38, 157);
    if (!offline && model.hasEct) {
        _gfx->printf("%dC", model.telemetry.ect);
    } else {
        _gfx->print("--C");
    }
}

void S3DashboardUI::drawCenterArch(const CanDashboardModel &model, bool espNowConnected,
                                   uint8_t espNowChannel, uint32_t lastEspNowRxMs, bool blink) {
    const int16_t cx = 240;
    const int16_t cy = 148;
    const int16_t rOuter = 104;
    const int16_t rInner = 86;
    const float kStartDeg = 165.0f;
    const float kTotalSweep = 210.0f;
    constexpr int kSegments = 30;
    const float segStep = kTotalSweep / static_cast<float>(kSegments);

    bool offline = (!espNowConnected || model.telemetry.busConnected == 0) && !_sweepActive;

    drawArcSafe(cx, cy, rOuter + 3, rOuter + 2, kStartDeg, kStartDeg + kTotalSweep, offline ? kColBorder : kColCyan);

    float rpmVal = offline ? 0.0f
                 : ((model.telemetry.rpm > 10000) ? 10000.0f : static_cast<float>(model.telemetry.rpm));
    int activeSegs = static_cast<int>(lroundf((rpmVal / 10000.0f) * kSegments));

    for (int i = 0; i < kSegments; i++) {
        float a0 = kStartDeg + static_cast<float>(i) * segStep + 0.8f;
        float a1 = a0 + segStep - 2.0f;
        bool isRedZone = (i >= 24);
        bool lit = (i < activeSegs);

        uint16_t c;
        if (lit) {
            c = isRedZone ? (blink ? kColRed : kColYellow) : ((i >= 18) ? kColBlue : kColCyan);
        } else {
            c = isRedZone ? 0x3800 : kColTrack;
        }
        drawArcSafe(cx, cy, rOuter, rInner, a0, a1, c);
    }

    _gfx->setTextSize(1);
    for (int i = 0; i <= 10; i++) {
        float deg = kStartDeg + (static_cast<float>(i) / 10.0f) * kTotalSweep;
        float rad = deg * kDegToRad;
        int16_t tx = cx + static_cast<int16_t>(cosf(rad) * (rInner - 11)) - (i == 10 ? 6 : 3);
        int16_t ty = cy + static_cast<int16_t>(sinf(rad) * (rInner - 11)) - 4;
        _gfx->setTextColor(i >= 9 ? kColRed : (offline ? kColDim : kColWhite));
        _gfx->setCursor(tx, ty);
        _gfx->printf("%d", i);
    }

    _gfx->setTextColor(kColTextDim);
    _gfx->setCursor(cx - 27, cy - 58);
    _gfx->print("x1000 RPM");

    char spdStr[8];
    if (offline) {
        snprintf(spdStr, sizeof(spdStr), "--");
    } else {
        snprintf(spdStr, sizeof(spdStr), "%u", static_cast<unsigned>(model.telemetry.speed));
    }
    _gfx->setTextSize(5);
    int16_t spdW = static_cast<int16_t>(strlen(spdStr) * 30);
    _gfx->setTextColor(offline ? kColDim : kColWhite);
    _gfx->setCursor(cx - spdW / 2, cy - 42);
    _gfx->print(spdStr);

    _gfx->setTextSize(2);
    _gfx->setTextColor(offline ? kColDim : kColTextDim);
    _gfx->setCursor(cx - 24, cy + 4);
    _gfx->print("km/h");

    uint16_t roadCol = offline ? kColBorder : kColBlue;
    _gfx->drawLine(cx - 20, 170, cx - 56, 192, roadCol);
    _gfx->drawLine(cx - 19, 170, cx - 54, 192, kColCyan);
    _gfx->drawLine(cx + 20, 170, cx + 56, 192, roadCol);
    _gfx->drawLine(cx + 19, 170, cx + 54, 192, kColCyan);

    if (_sweepActive || offline) {
        char pill[24];
        uint16_t pCol = kColCyan;
        if (_sweepActive) {
            snprintf(pill, sizeof(pill), "SELF TEST");
        } else if (!espNowConnected) {
            uint32_t age = (lastEspNowRxMs > 0) ? ((millis() - lastEspNowRxMs) / 1000UL) : (millis() / 1000UL);
            snprintf(pill, sizeof(pill), "NO LINK CH%u %lus",
                     static_cast<unsigned>(espNowChannel),
                     static_cast<unsigned long>(age));
            pCol = blink ? kColRed : kColAmber;
        } else {
            bool busErr = (model.readerBusState == CanBusState::BUS_OFF ||
                           model.readerBusState == CanBusState::ERROR);
            snprintf(pill, sizeof(pill), busErr ? "CAN ERR" : "ECU WAIT");
            pCol = busErr ? kColRed : kColAmber;
        }
        _gfx->fillRoundRect(cx - 54, 170, 108, 18, 4, kColPodBg);
        _gfx->drawRoundRect(cx - 54, 170, 108, 18, 4, pCol);
        _gfx->setTextSize(1);
        _gfx->setTextColor(pCol);
        int16_t pw = static_cast<int16_t>(strlen(pill) * 6);
        _gfx->setCursor(cx - pw / 2, 175);
        _gfx->print(pill);
    }
}

void S3DashboardUI::drawRightWing(const CanDashboardModel &model, bool offline) {
    drawChamferBox(354, 36, 120, 154, 14, 0, 14, 0, kColPodBg, offline ? kColBorder : kColBlue);

    drawIconFuel(362, 56, (!offline && model.hasFuel) ? kColCyan : kColDim);

    _gfx->setTextSize(1);
    _gfx->setTextColor(kColTextDim);
    _gfx->setCursor(382, 42);
    _gfx->print("F");
    _gfx->setCursor(382, 96);
    _gfx->print("E");

    int activeFuelSegs = (!offline && model.hasFuel)
                       ? static_cast<int>(lroundf((static_cast<float>(model.fuelLevel) / 100.0f) * 5.0f))
                       : 0;
    for (int i = 0; i < 5; i++) {
        int16_t sy = 86 - i * 8;
        uint16_t fc = (i < activeFuelSegs) ? ((i == 0 && activeFuelSegs == 1) ? kColRed : kColCyan) : kColTrack;
        _gfx->fillRect(380, sy, 10, 6, fc);
    }

    uint16_t vCol = (offline || !model.hasVolt) ? kColDim
                  : (model.telemetry.batteryVolt < 11.8f) ? kColRed
                  : (model.telemetry.batteryVolt < 12.5f) ? kColAmber : kColGreen;
    drawIconBattery(446, 44, vCol);

    _gfx->setTextSize(2);
    _gfx->setTextColor((offline || !model.hasVolt) ? kColDim : vCol);
    _gfx->setCursor(398, 66);
    if (!offline && model.hasVolt) {
        _gfx->printf("%.1f", model.telemetry.batteryVolt);
    } else {
        _gfx->print("--.-");
    }
    _gfx->setTextSize(1);
    _gfx->setTextColor(kColTextDim);
    _gfx->setCursor(454, 72);
    _gfx->print("V");

    _gfx->drawFastHLine(364, 110, 102, kColBorder);

    drawIconMoto(360, 144, offline ? kColDim : kColWhite);

    _gfx->setTextSize(1);
    _gfx->setTextColor(kColTextDim);
    _gfx->setCursor(398, 118);
    _gfx->print("TRIP");
    _gfx->setTextColor(kColWhite);
    _gfx->setCursor(398, 130);
    _gfx->printf("%.1f km", model.tripKm);

    _gfx->setTextColor(kColTextDim);
    _gfx->setCursor(398, 150);
    _gfx->print("MAX");
    _gfx->setTextColor(kColCyan);
    _gfx->setCursor(398, 162);
    _gfx->printf("%u km/h", static_cast<unsigned>(model.maxSpeed));
}

void S3DashboardUI::drawSensorStrip(const CanDashboardModel &model, bool offline) {
    _gfx->fillRoundRect(6, 196, 468, 62, 6, kColPodBg);
    _gfx->drawRoundRect(6, 196, 468, 62, 6, offline ? kColBorder : kColBlue);

    const int16_t colW = 66;
    const int16_t startX = 9;

    char vals[7][10];
    if (!offline && model.hasDecodedTelemetry) {
        snprintf(vals[0], sizeof(vals[0]), "%u%%", static_cast<unsigned>(model.telemetry.tps));
    } else {
        snprintf(vals[0], sizeof(vals[0]), "--%%");
    }
    if (!offline && model.hasMap) {
        snprintf(vals[1], sizeof(vals[1]), "%uk", static_cast<unsigned>(model.telemetry.map));
    } else {
        snprintf(vals[1], sizeof(vals[1]), "--");
    }
    if (!offline && model.hasIat) {
        snprintf(vals[2], sizeof(vals[2]), "%dC", model.telemetry.iat);
    } else {
        snprintf(vals[2], sizeof(vals[2]), "--C");
    }
    if (!offline && model.hasInj) {
        snprintf(vals[3], sizeof(vals[3]), "%uu", static_cast<unsigned>(model.injectorRaw));
    } else {
        snprintf(vals[3], sizeof(vals[3]), "--");
    }
    if (!offline && model.hasTiming) {
        snprintf(vals[4], sizeof(vals[4]), "%.0fd", model.timingAdvance);
    } else {
        snprintf(vals[4], sizeof(vals[4]), "--");
    }
    if (!offline && model.hasStft) {
        snprintf(vals[5], sizeof(vals[5]), "%+.0f%%", model.stft);
    } else {
        snprintf(vals[5], sizeof(vals[5]), "--%%");
    }
    if (!offline && model.hasO2) {
        snprintf(vals[6], sizeof(vals[6]), "%.2fV", model.o2Voltage);
    } else {
        snprintf(vals[6], sizeof(vals[6]), "--V");
    }

    static const char *kLabels[7] = { "TPS", "MAP", "IAT", "INJ", "IGN", "STFT", "O2" };

    for (int i = 0; i < 7; i++) {
        int16_t cx = startX + i * colW;
        int16_t midX = cx + colW / 2;
        if (i > 0) {
            _gfx->drawFastVLine(cx, 202, 50, kColBorder);
        }

        uint16_t icCol = offline ? kColDim : kColCyan;
        int16_t iconX = midX - 7;
        int16_t iconY = 202;
        switch (i) {
            case 0: drawIconThrottle(iconX, iconY, icCol); break;
            case 1: drawIconMiniGauge(iconX - 2, iconY - 1, icCol); break;
            case 2: drawIconTemp(iconX, iconY, icCol); break;
            case 3: drawIconInjector(iconX, iconY, icCol); break;
            case 4: drawIconSpark(iconX, iconY, icCol); break;
            case 5: drawIconSliders(iconX, iconY, icCol); break;
            case 6: drawIconO2(iconX, iconY, (!offline && model.hasO2) ? icCol : kColDim); break;
        }

        _gfx->setTextSize(1);
        _gfx->setTextColor(kColTextDim);
        int16_t lw = static_cast<int16_t>(strlen(kLabels[i]) * 6);
        _gfx->setCursor(midX - lw / 2, 222);
        _gfx->print(kLabels[i]);

        bool hasVal = !offline && ((i == 0 && model.hasDecodedTelemetry) ||
                                   (i == 1 && model.hasMap) ||
                                   (i == 2 && model.hasIat) ||
                                   (i == 3 && model.hasInj) ||
                                   (i == 4 && model.hasTiming) ||
                                   (i == 5 && model.hasStft) ||
                                   (i == 6 && model.hasO2));
        _gfx->setTextSize(1);
        _gfx->setTextColor(hasVal ? kColWhite : kColDim);
        int16_t vw = static_cast<int16_t>(strlen(vals[i]) * 6);
        _gfx->setCursor(midX - vw / 2, 238);
        _gfx->print(vals[i]);
    }
}

void S3DashboardUI::drawMoreButton(int16_t x, int16_t y, int16_t w, int16_t h) {
    uint8_t curIdx = static_cast<uint8_t>(_screenMode);
    S3ScreenMode nextMode = static_cast<S3ScreenMode>((curIdx + 1U) % kModeCount);

    drawChamferBox(x, y, w, h, 10, 0, 0, 0, kColPodBg, kColCyan);
    drawIconGrid(x + 14, y + (h - 12) / 2, kColCyan);

    _gfx->setTextSize(2);
    _gfx->setTextColor(kColWhite);
    _gfx->setCursor(x + 34, y + (h >= 46 ? 10 : 6));
    _gfx->print("MORE");

    _gfx->setTextSize(1);
    _gfx->setTextColor(kColCyan);
    _gfx->setCursor(x + 34, y + (h >= 46 ? 32 : 25));
    _gfx->printf("%u/4 -> %s",
                 static_cast<unsigned>(curIdx + 1U),
                 modeShortName(nextMode));
}

void S3DashboardUI::drawDashboardBottomStrip(const CanDashboardModel &model, bool blink) {
    bool hasDtc = (model.dtcCount > 0);
    uint16_t dtcFill = hasDtc ? kColRedBg : kColPodBg;
    uint16_t dtcBorder = hasDtc ? (blink ? kColRed : kColAmber)
                       : (model.dtcChecked ? kColGreen : kColBorder);
    drawChamferBox(kDiagPillX, kDiagPillY, kDiagPillW, kDiagPillH, 0, 10, 0, 0, dtcFill, dtcBorder);

    if (hasDtc) {
        drawIconWarning(kDiagPillX + 10, kDiagPillY + 17, blink ? kColRed : kColAmber);
        uint8_t idx = (_dtcDisplayIndex < model.dtcCount) ? _dtcDisplayIndex : 0;
        _gfx->setTextSize(2);
        _gfx->setTextColor(kColRed);
        _gfx->setCursor(kDiagPillX + 34, kDiagPillY + 12);
        _gfx->print(model.dtcCodes[idx]);

        _gfx->setTextSize(1);
        _gfx->setTextColor(kColAmber);
        _gfx->setCursor(kDiagPillX + 34, kDiagPillY + 33);
        _gfx->print(lookupDtcDescription(model.dtcCodes[idx]));
    } else if (model.dtcChecked) {
        drawIconCheckEngine(kDiagPillX + 10, kDiagPillY + 18, kColGreen);
        _gfx->setTextSize(2);
        _gfx->setTextColor(kColGreen);
        _gfx->setCursor(kDiagPillX + 34, kDiagPillY + 17);
        _gfx->print("0 DTC");
    } else {
        drawIconCheckEngine(kDiagPillX + 10, kDiagPillY + 18, kColDim);
        _gfx->setTextSize(2);
        _gfx->setTextColor(kColDim);
        _gfx->setCursor(kDiagPillX + 34, kDiagPillY + 17);
        _gfx->print("DTC --");
    }

    bool frzOpen = (_modalMode == S3ModalMode::FREEZE_FRAME);
    _gfx->fillRoundRect(kBtnFrzX, kBtnFrzY, kBtnFrzW, kBtnFrzH, 5, kColPodBg);
    _gfx->drawRoundRect(kBtnFrzX, kBtnFrzY, kBtnFrzW, kBtnFrzH, 5, frzOpen ? kColCyan : kColBorder);
    drawIconDoc(kBtnFrzX + 24, kBtnFrzY + 10, model.freezeFrame.valid ? kColCyan : kColWhite);
    _gfx->setTextSize(1);
    _gfx->setTextColor(kColTextDim);
    _gfx->setCursor(kBtnFrzX + 22, kBtnFrzY + 34);
    _gfx->print("FRZ");

    _gfx->fillRoundRect(kBtnClrX, kBtnClrY, kBtnClrW, kBtnClrH, 5, _clearConfirmActive ? kColRedBg : kColPodBg);
    _gfx->drawRoundRect(kBtnClrX, kBtnClrY, kBtnClrW, kBtnClrH, 5, _clearConfirmActive ? kColRed : kColBorder);
    drawIconTrash(kBtnClrX + 24, kBtnClrY + 10, _clearConfirmActive ? kColYellow : kColAmber);
    _gfx->setTextColor(_clearConfirmActive ? kColYellow : kColTextDim);
    const char *clrTxt = _clearConfirmActive ? "OK?" : "CLR";
    int16_t clw = static_cast<int16_t>(strlen(clrTxt) * 6);
    _gfx->setCursor(kBtnClrX + (kBtnClrW - clw) / 2, kBtnClrY + 34);
    _gfx->print(clrTxt);

    bool infoOpen = (_modalMode == S3ModalMode::SYSTEM_INFO);
    _gfx->fillRoundRect(kBtnInfoX, kBtnInfoY, kBtnInfoW, kBtnInfoH, 5, kColPodBg);
    _gfx->drawRoundRect(kBtnInfoX, kBtnInfoY, kBtnInfoW, kBtnInfoH, 5, infoOpen ? kColCyan : kColBorder);
    drawIconInfo(kBtnInfoX + 24, kBtnInfoY + 10, infoOpen ? kColCyan : kColWhite);
    _gfx->setTextColor(kColTextDim);
    _gfx->setCursor(kBtnInfoX + 19, kBtnInfoY + 34);
    _gfx->print("INFO");

    drawMoreButton(kMoreBtnX, kMoreBtnY, kMoreBtnW, kMoreBtnH);
}

// =============================================================================
// Chế độ 2/4: Bản đồ số Slippy Map (giống AppMap esp32p4-7inch) + GPS
// =============================================================================

void S3DashboardUI::drawMapTilesAndRoute(const S3GpsService &gps, S3MapService &mapService,
                                         const S3MapWifiSync &wifiSync, bool blink) {
    const int zoom = mapService.getZoom();
    const S3MapProvider prov = mapService.getProvider();
    int32_t centerPx = 0;
    int32_t centerPy = 0;
    mapService.getCenterPixel(centerPx, centerPy);

    int32_t topLeftWorldX = centerPx - (kMapVw / 2);
    int32_t topLeftWorldY = centerPy - (kMapVh / 2);

    int minTileX = floorDiv(topLeftWorldX, static_cast<int>(S3MapService::kTileSize));
    int maxTileX = floorDiv(topLeftWorldX + kMapVw - 1, static_cast<int>(S3MapService::kTileSize));
    int minTileY = floorDiv(topLeftWorldY, static_cast<int>(S3MapService::kTileSize));
    int maxTileY = floorDiv(topLeftWorldY + kMapVh - 1, static_cast<int>(S3MapService::kTileSize));

    int realCount = 0;
    int totalDrawn = 0;

    for (int ty = minTileY; ty <= maxTileY; ty++) {
        for (int tx = minTileX; tx <= maxTileX; tx++) {
            int16_t screenX = static_cast<int16_t>(kMapVx + (tx * static_cast<int32_t>(S3MapService::kTileSize) - topLeftWorldX));
            int16_t screenY = static_cast<int16_t>(kMapVy + (ty * static_cast<int32_t>(S3MapService::kTileSize) - topLeftWorldY));
            bool isReal = false;
            const uint16_t *bmp = mapService.getTileBitmap(zoom, tx, ty, prov, &isReal);
            if (bmp != nullptr) {
                _gfx->draw16bitRGBBitmap(screenX, screenY, const_cast<uint16_t *>(bmp),
                                         static_cast<int16_t>(S3MapService::kTileSize),
                                         static_cast<int16_t>(S3MapService::kTileSize));
                totalDrawn++;
                if (isReal) {
                    realCount++;
                }
            }
        }
    }

    // Dọn phần tile tràn ra ngoài mép trái / trên / dưới / phải
    _gfx->fillRect(0, 30, kMapVx, TFT_UI_HEIGHT - 30, kColBg);
    _gfx->fillRect(kMapVx + kMapVw, 30, TFT_UI_WIDTH - (kMapVx + kMapVw), TFT_UI_HEIGHT - 30, kColBg);
    _gfx->fillRect(0, kMapVy + kMapVh, TFT_UI_WIDTH, TFT_UI_HEIGHT - (kMapVy + kMapVh), kColBg);

    const int16_t vcx = kMapVx + kMapVw / 2;
    const int16_t vcy = kMapVy + kMapVh / 2;

    // Vẽ đường đi GPS (breadcrumbs) trực tiếp theo hệ Web Mercator
    size_t ptCount = gps.getTrackCount();
    if (ptCount > 0) {
        auto toScreen = [&](double lat, double lon, float &sx, float &sy) {
            int32_t wx = 0;
            int32_t wy = 0;
            S3MapService::latLonToPixel(lat, lon, zoom, wx, wy);
            sx = static_cast<float>(vcx + (wx - centerPx));
            sy = static_cast<float>(vcy + (wy - centerPy));
        };

        S3GpsTrackPoint prevPt = {};
        if (gps.getTrackPoint(0, prevPt)) {
            float ox = 0.0f, oy = 0.0f;
            toScreen(prevPt.lat, prevPt.lon, ox, oy);
            if (ox >= kMapVx + 3 && ox < kMapVx + kMapVw - 3 && oy >= kMapVy + 3 && oy < kMapVy + kMapVh - 3) {
                _gfx->fillCircle(static_cast<int16_t>(ox), static_cast<int16_t>(oy), 3, kColGreen);
            }

            for (size_t i = 1; i < ptCount; i++) {
                S3GpsTrackPoint curPt = {};
                if (!gps.getTrackPoint(i, curPt)) {
                    continue;
                }
                float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
                toScreen(prevPt.lat, prevPt.lon, x0, y0);
                toScreen(curPt.lat, curPt.lon, x1, y1);
                if (clipLineToRect(x0, y0, x1, y1, kMapVx + 1, kMapVy + 1, kMapVw - 2, kMapVh - 2)) {
                    int16_t ix0 = static_cast<int16_t>(lroundf(x0));
                    int16_t iy0 = static_cast<int16_t>(lroundf(y0));
                    int16_t ix1 = static_cast<int16_t>(lroundf(x1));
                    int16_t iy1 = static_cast<int16_t>(lroundf(y1));
                    _gfx->drawLine(ix0, iy0, ix1, iy1, kColCyan);
                    _gfx->drawLine(ix0 + 1, iy0, ix1 + 1, iy1, kColBlue);
                }
                prevPt = curPt;
            }
        }
    }

    // Vẽ marker GPS hoặc tâm bản đồ
    const S3GpsData &gd = gps.getData();
    if (gd.hasFix) {
        int32_t gpx = 0, gpy = 0;
        S3MapService::latLonToPixel(gd.latitude, gd.longitude, zoom, gpx, gpy);
        int16_t mx = static_cast<int16_t>(vcx + (gpx - centerPx));
        int16_t my = static_cast<int16_t>(vcy + (gpy - centerPy));

        if (mx >= kMapVx + 8 && mx < kMapVx + kMapVw - 8 && my >= kMapVy + 8 && my < kMapVy + kMapVh - 8) {
            if (blink) {
                _gfx->drawCircle(mx, my, 12, kColCyan);
            }
            _gfx->fillCircle(mx, my, 6, kColBlue);
            float rad = (gd.courseDeg - 90.0f) * kDegToRad;
            int16_t tipX = mx + static_cast<int16_t>(lroundf(cosf(rad) * 10.0f));
            int16_t tipY = my + static_cast<int16_t>(lroundf(sinf(rad) * 10.0f));
            int16_t lx = mx + static_cast<int16_t>(lroundf(cosf(rad + 2.4f) * 6.0f));
            int16_t ly = my + static_cast<int16_t>(lroundf(sinf(rad + 2.4f) * 6.0f));
            int16_t rx = mx + static_cast<int16_t>(lroundf(cosf(rad - 2.4f) * 6.0f));
            int16_t ry = my + static_cast<int16_t>(lroundf(sinf(rad - 2.4f) * 6.0f));
            _gfx->fillTriangle(tipX, tipY, lx, ly, rx, ry, kColYellow);
        }
    } else if (!mapService.isFollowGps()) {
        _gfx->drawCircle(vcx, vcy, 6, kColAmber);
        _gfx->drawFastHLine(vcx - 9, vcy, 19, kColAmber);
        _gfx->drawFastVLine(vcx, vcy - 9, 19, kColAmber);
    }

    // Pill trạng thái nổi góc trên trái bản đồ
    _gfx->fillRoundRect(kMapVx + 4, kMapVy + 4, 212, 18, 4, kColPodBg);
    _gfx->drawRoundRect(kMapVx + 4, kMapVy + 4, 212, 18, 4, kColBorder);
    _gfx->setTextSize(1);
    _gfx->setTextColor(kColCyan);
    _gfx->setCursor(kMapVx + 9, kMapVy + 9);

    const char *srcTxt = !mapService.isSdMounted() ? "NO SD"
                       : (mapService.isDownloading() ? "DL..." : (realCount > 0 ? "SD OK" : "GRID"));
    _gfx->printf("Z%d | %s | %s (%d/%d)",
                 zoom,
                 mapService.getProviderShortName(),
                 srcTxt,
                 realCount,
                 totalDrawn);

    // Banner hướng dẫn nếu đang mở WiFi AP Setup
    if (wifiSync.getState() == S3WifiSyncState::AP_PORTAL) {
        _gfx->fillRoundRect(kMapVx + 4, kMapVy + 25, 250, 18, 4, kColTopBar);
        _gfx->drawRoundRect(kMapVx + 4, kMapVy + 25, 250, 18, 4, kColYellow);
        _gfx->setTextColor(kColYellow);
        _gfx->setCursor(kMapVx + 10, kMapVy + 30);
        _gfx->print("WIFI: ESP32-S3-MAP-SYNC -> 192.168.4.1");
    }

    // Thanh thước tỷ lệ động (Web Mercator resolution) ở góc dưới trái
    double centerLat = 21.0285;
    double centerLon = 105.8542;
    mapService.getCenter(centerLat, centerLon);
    double mpp = S3MapService::getResolutionMetersPerPixel(centerLat, zoom);
    double targetMeters = mpp * 60.0;
    static const int kSteps[] = { 10, 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000, 50000, 100000 };
    int niceMeters = 500;
    for (size_t i = 0; i < sizeof(kSteps) / sizeof(kSteps[0]); i++) {
        if (targetMeters <= static_cast<double>(kSteps[i])) {
            niceMeters = kSteps[i];
            break;
        }
    }
    int16_t barPx = static_cast<int16_t>(lround(static_cast<double>(niceMeters) / mpp));
    if (barPx < 24) barPx = 24;
    if (barPx > 100) barPx = 100;

    _gfx->fillRoundRect(kMapVx + 4, kMapVy + kMapVh - 22, barPx + 14, 18, 3, kColPodBg);
    _gfx->drawFastHLine(kMapVx + 10, kMapVy + kMapVh - 8, barPx, kColWhite);
    _gfx->drawFastVLine(kMapVx + 10, kMapVy + kMapVh - 11, 5, kColWhite);
    _gfx->drawFastVLine(kMapVx + 10 + barPx, kMapVy + kMapVh - 11, 5, kColWhite);
    _gfx->setTextColor(kColWhite);
    _gfx->setCursor(kMapVx + 12, kMapVy + kMapVh - 19);
    if (niceMeters >= 1000) {
        _gfx->printf("%d km", niceMeters / 1000);
    } else {
        _gfx->printf("%d m", niceMeters);
    }

    _gfx->drawRect(kMapVx, kMapVy, kMapVw, kMapVh, gd.hasFix ? kColCyan : kColBorder);
}

void S3DashboardUI::drawMapControlPanel(const CanDashboardModel &model, const S3GpsData &gps,
                                        const S3MapService &mapService, bool offline) {
    _gfx->fillRoundRect(kMapPanelX, kMapPanelY, kMapPanelW, kMapPanelH, 6, kColPodBg);
    _gfx->drawRoundRect(kMapPanelX, kMapPanelY, kMapPanelW, kMapPanelH, 6, kColBorder);

    auto drawCtrlBtn = [&](int16_t x, int16_t y, int16_t w, int16_t h,
                           const char *lbl, uint16_t bCol, uint16_t tCol, uint16_t bgCol) {
        _gfx->fillRoundRect(x, y, w, h, 4, bgCol);
        _gfx->drawRoundRect(x, y, w, h, 4, bCol);
        _gfx->setTextSize(1);
        _gfx->setTextColor(tCol);
        int16_t tw = static_cast<int16_t>(strlen(lbl) * 6);
        _gfx->setCursor(x + (w - tw) / 2, y + (h - 8) / 2);
        _gfx->print(lbl);
    };

    drawCtrlBtn(kMapZoomInX, kMapZoomInY, kMapZoomInW, kMapZoomH, "+", kColCyan, kColWhite, kColPodHdr);
    drawCtrlBtn(kMapZoomOutX, kMapZoomOutY, kMapZoomOutW, kMapZoomH, "-", kColCyan, kColWhite, kColPodHdr);

    drawCtrlBtn(kMapLayerX, kMapLayerY, kMapBtnW, kMapBtnH,
                mapService.getProviderShortName(), kColBlue, kColCyan, kColPodHdr);

    const S3MapCity *city = S3MapService::getCity(mapService.getCurrentCityIndex());
    char cityLbl[14] = "CITY";
    if (city != nullptr) {
        snprintf(cityLbl, sizeof(cityLbl), "%.12s", city->name);
    }
    drawCtrlBtn(kMapCityX, kMapCityY, kMapBtnW, kMapBtnH,
                cityLbl, kColBorder, kColWhite, kColPodHdr);

    bool follow = mapService.isFollowGps();
    drawCtrlBtn(kMapFollowX, kMapFollowY, kMapBtnW, kMapBtnH,
                follow ? "GPS: BAM" : "GPS: TU DO",
                follow ? kColGreen : kColBorder,
                follow ? kColGreen : kColTextDim,
                kColPodHdr);

    _gfx->drawFastHLine(kMapPanelX + 6, 154, kMapPanelW - 12, kColBorder);

    _gfx->setTextSize(1);
    _gfx->setTextColor(gps.hasFix ? kColGreen : (gps.connected ? kColAmber : kColRed));
    _gfx->setCursor(kMapPanelX + 6, 160);
    const char *fixTxt = gps.hasFix ? ((gps.fixMode == 2) ? "2D" : "3D")
                                    : (gps.connected ? "WAIT" : "OFF");
    _gfx->printf("SAT:%u/%u %s",
                 static_cast<unsigned>(gps.satellites),
                 static_cast<unsigned>(gps.satellitesInView),
                 fixTxt);

    _gfx->setTextColor(gps.hasFix ? kColWhite : kColDim);
    _gfx->setCursor(kMapPanelX + 6, 176);
    if (gps.hasFix) {
        _gfx->printf("GPS:%3.0f km/h", gps.speedKmh);
    } else {
        _gfx->print("GPS: -- km/h");
    }

    _gfx->setTextColor(offline ? kColDim : kColCyan);
    _gfx->setCursor(kMapPanelX + 6, 191);
    if (!offline) {
        _gfx->printf("CAN:%3u km/h", static_cast<unsigned>(model.telemetry.speed));
    } else {
        _gfx->print("CAN: -- km/h");
    }

    double lat = 0.0;
    double lon = 0.0;
    if (gps.hasFix) {
        lat = gps.latitude;
        lon = gps.longitude;
    } else {
        mapService.getCenter(lat, lon);
    }
    _gfx->setTextColor(kColTextDim);
    _gfx->setCursor(kMapPanelX + 6, 208);
    _gfx->printf("LA:%.4f", lat);
    _gfx->setCursor(kMapPanelX + 6, 222);
    _gfx->printf("LO:%.4f", lon);

    _gfx->setTextColor(kColWhite);
    _gfx->setCursor(kMapPanelX + 6, 238);
    _gfx->printf("TRK:%.2f km", gps.tripKm);
    _gfx->setTextColor(kColTextDim);
    _gfx->setCursor(kMapPanelX + 6, 253);
    _gfx->printf("SD:%lu DL:%lu",
                 static_cast<unsigned long>(mapService.getSdHitCount()),
                 static_cast<unsigned long>(mapService.getDownloadedCount()));
}

// =============================================================================
// Chế độ 3/4: Thông tin lỗi & Chẩn đoán
// =============================================================================

void S3DashboardUI::drawFaultsScreen(const CanDashboardModel &model, bool espNowConnected,
                                     uint8_t espNowChannel, uint32_t lastEspNowRxMs, bool blink) {
    bool hasDtc = (model.dtcCount > 0);
    uint16_t dtcBorder = hasDtc ? (blink ? kColRed : kColAmber) : (model.dtcChecked ? kColGreen : kColBorder);
    _gfx->fillRoundRect(6, 34, 248, 236, 6, kColPodBg);
    _gfx->drawRoundRect(6, 34, 248, 236, 6, dtcBorder);
    _gfx->fillRoundRect(7, 35, 246, 20, 4, hasDtc ? kColRedBg : kColPodHdr);

    _gfx->setTextSize(1);
    _gfx->setTextColor(hasDtc ? kColYellow : kColCyan);
    _gfx->setCursor(14, 41);
    _gfx->printf("DTC FAULT CODES (%u STORED / %u PEND)",
                 static_cast<unsigned>(model.dtcCount),
                 static_cast<unsigned>(model.pendingDtcCount));

    if (hasDtc) {
        for (uint8_t i = 0; i < model.dtcCount && i < CanDashboardModel::kMaxDtcs; i++) {
            int16_t ry = 64 + static_cast<int16_t>(i) * 24;
            _gfx->fillRoundRect(12, ry - 3, 236, 20, 3, kColBg);
            _gfx->setTextSize(1);
            _gfx->setTextColor(kColTextDim);
            _gfx->setCursor(18, ry + 3);
            _gfx->printf("%u.", static_cast<unsigned>(i + 1U));

            _gfx->setTextColor(kColRed);
            _gfx->setCursor(36, ry + 3);
            _gfx->print(model.dtcCodes[i]);

            _gfx->setTextColor(kColAmber);
            _gfx->setCursor(82, ry + 3);
            _gfx->print(lookupDtcDescription(model.dtcCodes[i]));
        }
    } else if (model.dtcChecked) {
        drawIconCheckEngine(118, 108, kColGreen);
        _gfx->setTextSize(2);
        _gfx->setTextColor(kColGreen);
        _gfx->setCursor(74, 134);
        _gfx->print("0 FAULTS");
        _gfx->setTextSize(1);
        _gfx->setTextColor(kColTextDim);
        _gfx->setCursor(54, 160);
        _gfx->print("HE THONG ECU BINH THUONG");
    } else {
        drawIconCheckEngine(118, 108, kColDim);
        _gfx->setTextSize(1);
        _gfx->setTextColor(kColAmber);
        _gfx->setCursor(62, 134);
        _gfx->print("CHUA QUET MA LOI DTC");
        _gfx->setTextColor(kColTextDim);
        _gfx->setCursor(46, 152);
        _gfx->print("NHAN [READ DTC] DE KIEM TRA");
    }

    _gfx->fillRoundRect(260, 34, 214, 118, 6, kColPodBg);
    _gfx->drawRoundRect(260, 34, 214, 118, 6, model.freezeFrame.valid ? kColCyan : kColBorder);
    _gfx->fillRoundRect(261, 35, 212, 18, 4, kColPodHdr);

    _gfx->setTextSize(1);
    _gfx->setTextColor(kColCyan);
    _gfx->setCursor(268, 40);
    _gfx->print("FREEZE FRAME (MODE 02)");

    const FreezeFrameData &ff = model.freezeFrame;
    if (ff.valid) {
        _gfx->setTextColor(kColAmber);
        _gfx->setCursor(268, 60);
        _gfx->printf("DTC : %s", ff.dtc[0] ? ff.dtc : "NONE");
        _gfx->setTextColor(kColWhite);
        _gfx->setCursor(268, 78);
        _gfx->printf("RPM : %-5u   SPD : %u km/h",
                     static_cast<unsigned>(ff.rpm),
                     static_cast<unsigned>(ff.speed));
        _gfx->setCursor(268, 96);
        _gfx->printf("ECT : %-4dC   TPS : %u %%",
                     ff.ect,
                     static_cast<unsigned>(ff.tps));
        _gfx->setCursor(268, 114);
        _gfx->printf("MAP : %u kPa", static_cast<unsigned>(ff.map));
    } else {
        _gfx->setTextColor(kColTextDim);
        _gfx->setCursor(316, 84);
        _gfx->print("NO FREEZE DATA");
        _gfx->setCursor(298, 102);
        _gfx->print("(NHAN [READ FRZ] BEN DUOI)");
    }

    _gfx->fillRoundRect(260, 156, 214, 114, 6, kColPodBg);
    _gfx->drawRoundRect(260, 156, 214, 114, 6, kColBorder);
    _gfx->fillRoundRect(261, 157, 212, 18, 4, kColPodHdr);

    _gfx->setTextColor(kColCyan);
    _gfx->setCursor(268, 162);
    _gfx->print("SYSTEM LINK & PEAKS");

    _gfx->setTextColor(espNowConnected ? kColGreen : kColRed);
    _gfx->setCursor(268, 182);
    if (espNowConnected) {
        _gfx->printf("NOW: CH%u RX=%lu DROP=%lu",
                     static_cast<unsigned>(espNowChannel),
                     static_cast<unsigned long>(model.espNowRxCount),
                     static_cast<unsigned long>(model.espNowDropped));
    } else {
        uint32_t age = (lastEspNowRxMs > 0) ? ((millis() - lastEspNowRxMs) / 1000UL) : (millis() / 1000UL);
        _gfx->printf("NOW: CH%u NO LINK (%lus)",
                     static_cast<unsigned>(espNowChannel),
                     static_cast<unsigned long>(age));
    }

    _gfx->setTextColor(kColWhite);
    _gfx->setCursor(268, 198);
    _gfx->printf("CAN: %s %luk | %lufps | %uID",
                 espNowConnected ? HondaCan::stateToString(model.readerBusState) : "OFF",
                 static_cast<unsigned long>(model.readerBitrate) / 1000UL,
                 static_cast<unsigned long>(model.fps),
                 static_cast<unsigned>(model.uniqueIdCount));

    _gfx->setTextColor(kColCyan);
    _gfx->setCursor(268, 216);
    _gfx->printf("PK : %urpm | %ukm/h | ECT %dC",
                 static_cast<unsigned>(model.maxRpm),
                 static_cast<unsigned>(model.maxSpeed),
                 model.hasMaxEct ? model.maxEct : 0);

    _gfx->setTextColor(kColWhite);
    _gfx->setCursor(268, 234);
    if (model.hasVoltRange) {
        _gfx->printf("BAT: %.1fV - %.1fV | TRIP %.1fkm", model.minVolt, model.maxVolt, model.tripKm);
    } else {
        _gfx->printf("BAT: -- | TRIP %.1fkm", model.tripKm);
    }

    _gfx->setTextColor(kColTextDim);
    _gfx->setCursor(268, 250);
    _gfx->printf("SRC: %s | RX Frames: %lu",
                 CanDecoder::sourceToBadge(model.source),
                 static_cast<unsigned long>(model.readerRxCount));
}

// =============================================================================
// Chế độ 4/4: Debug Raw Bytes IN/OUT (trên) & Full giá trị đơn giản (dưới)
// =============================================================================

void S3DashboardUI::drawDebugScreen(const CanDashboardModel &model, const S3GpsData &gps,
                                    const S3DebugViewData &debugData, bool offline) {
    _gfx->fillRoundRect(6, 34, 468, 132, 6, kColPodBg);
    _gfx->drawRoundRect(6, 34, 468, 132, 6, debugData.paused ? kColAmber : kColBlue);
    _gfx->fillRoundRect(7, 35, 466, 18, 4, kColPodHdr);

    _gfx->setTextSize(1);
    _gfx->setTextColor(kColCyan);
    _gfx->setCursor(12, 40);
    _gfx->print("RAW CAN BYTES (IN / OUT)");

    _gfx->setTextColor(kColWhite);
    _gfx->setCursor(190, 40);
    _gfx->printf("IN:%lu  OUT:%lu  FPS:%lu",
                 static_cast<unsigned long>(debugData.totalIn),
                 static_cast<unsigned long>(debugData.totalOut),
                 static_cast<unsigned long>(model.fps));

    if (debugData.paused) {
        _gfx->setTextColor(kColAmber);
        _gfx->setCursor(414, 40);
        _gfx->print("[PAUSED]");
    }

    if (debugData.entries == nullptr || debugData.entryCount == 0) {
        _gfx->setTextColor(kColTextDim);
        _gfx->setCursor(140, 102);
        _gfx->print("CHUA CO KHUNG CAN IN/OUT NAO");
    } else {
        constexpr size_t kMaxRows = 7;
        size_t rows = (debugData.entryCount < kMaxRows) ? debugData.entryCount : kMaxRows;
        uint32_t now = millis();

        for (size_t r = 0; r < rows; r++) {
            const S3RawLogEntry &e = debugData.entries[debugData.entryCount - 1U - r];
            int16_t ry = 58 + static_cast<int16_t>(r) * 15;

            _gfx->setTextColor(e.isOut ? kColYellow : kColGreen);
            _gfx->setCursor(12, ry);
            _gfx->print(e.isOut ? "OUT" : "IN ");

            _gfx->setTextColor(kColWhite);
            _gfx->setCursor(36, ry);
            _gfx->printf("%08lX %c [%u]",
                         static_cast<unsigned long>(e.id),
                         e.extd ? 'E' : 'S',
                         static_cast<unsigned>(e.dlc));

            char hexStr[28] = {0};
            size_t off = 0;
            uint8_t dlc = (e.dlc > CAN_MAX_DLC) ? CAN_MAX_DLC : e.dlc;
            for (uint8_t b = 0; b < dlc && off < sizeof(hexStr) - 3; b++) {
                off += snprintf(hexStr + off, sizeof(hexStr) - off, "%02X ", e.data[b]);
            }
            _gfx->setTextColor(e.isOut ? kColAmber : kColCyan);
            _gfx->setCursor(124, ry);
            _gfx->print(hexStr);

            uint32_t ageMs = now - e.timestampMs;
            _gfx->setTextColor(kColTextDim);
            _gfx->setCursor(320, ry);
            if (e.count > 1) {
                _gfx->printf("x%-4u %lums", static_cast<unsigned>(e.count), static_cast<unsigned long>(ageMs));
            } else {
                _gfx->printf("      %lums", static_cast<unsigned long>(ageMs));
            }
        }
    }

    _gfx->fillRoundRect(6, 170, 468, 100, 6, kColPodBg);
    _gfx->drawRoundRect(6, 170, 468, 100, 6, kColBorder);
    _gfx->fillRoundRect(7, 171, 466, 16, 4, kColPodHdr);

    _gfx->setTextColor(kColCyan);
    _gfx->setCursor(12, 175);
    _gfx->printf("ALL VALUES (%s | %s)",
                 CanDecoder::sourceToBadge(model.source),
                 offline ? "OFFLINE" : "LIVE");

    const int16_t colX[4] = { 12, 128, 244, 360 };
    const int16_t rowY[5] = { 192, 207, 222, 237, 252 };

    auto printKv = [&](int col, int row, uint16_t valCol, const char *fmt, ...) {
        char buf[24];
        va_list args;
        va_start(args, fmt);
        vsnprintf(buf, sizeof(buf), fmt, args);
        va_end(args);
        _gfx->setTextColor(valCol);
        _gfx->setCursor(colX[col], rowY[row]);
        _gfx->print(buf);
    };

    printKv(0, 0, offline ? kColDim : kColWhite, "RPM : %u", static_cast<unsigned>(model.telemetry.rpm));
    printKv(0, 1, offline ? kColDim : kColWhite, "SPD : %u km/h", static_cast<unsigned>(model.telemetry.speed));
    printKv(0, 2, offline ? kColDim : kColWhite, "TPS : %u%%", static_cast<unsigned>(model.telemetry.tps));
    printKv(0, 3, (offline || !model.hasLoad) ? kColDim : kColWhite,
            model.hasLoad ? "LOAD: %u%%" : "LOAD: --", static_cast<unsigned>(model.engineLoad));
    printKv(0, 4, (offline || !model.hasEct) ? kColDim : kColCyan,
            model.hasEct ? "ECT : %dC" : "ECT : --", model.telemetry.ect);

    printKv(1, 0, (offline || !model.hasIat) ? kColDim : kColWhite,
            model.hasIat ? "IAT : %dC" : "IAT : --", model.telemetry.iat);
    printKv(1, 1, (offline || !model.hasMap) ? kColDim : kColWhite,
            model.hasMap ? "MAP : %ukPa" : "MAP : --", static_cast<unsigned>(model.telemetry.map));
    printKv(1, 2, (offline || !model.hasVolt) ? kColDim : kColGreen,
            model.hasVolt ? "BAT : %.1fV" : "BAT : --", model.telemetry.batteryVolt);
    printKv(1, 3, (offline || !model.hasInj) ? kColDim : kColWhite,
            model.hasInj ? "INJ : %u" : "INJ : --", static_cast<unsigned>(model.injectorRaw));
    printKv(1, 4, (offline || !model.hasTiming) ? kColDim : kColWhite,
            model.hasTiming ? "IGN : %.1fd" : "IGN : --", model.timingAdvance);

    printKv(2, 0, (offline || !model.hasStft) ? kColDim : kColWhite,
            model.hasStft ? "STFT: %+.1f%%" : "STFT: --", model.stft);
    printKv(2, 1, (offline || !model.hasO2) ? kColDim : kColWhite,
            model.hasO2 ? "O2  : %.2fV" : "O2  : --", model.o2Voltage);
    printKv(2, 2, (offline || !model.hasFuel) ? kColDim : kColCyan,
            model.hasFuel ? "FUEL: %u%%" : "FUEL: --", static_cast<unsigned>(model.fuelLevel));
    printKv(2, 3, model.dtcCount > 0 ? kColRed : kColGreen,
            "DTC : %u (%uP)", static_cast<unsigned>(model.dtcCount), static_cast<unsigned>(model.pendingDtcCount));
    printKv(2, 4, kColWhite, "TRIP: %.1fkm", model.tripKm);

    printKv(3, 0, gps.hasFix ? kColGreen : (gps.connected ? kColAmber : kColRed),
            "GPS : %s(%u/%u)", gps.hasFix ? "FIX" : (gps.connected ? "NOFX" : "OFF"),
            static_cast<unsigned>(gps.satellites),
            static_cast<unsigned>(gps.satellitesInView));
    if (gps.hasFix) {
        printKv(3, 1, kColWhite, "GSPD: %.0fkm/h", gps.speedKmh);
        printKv(3, 2, kColWhite, "LAT : %.4f", gps.latitude);
        printKv(3, 3, kColWhite, "LON : %.4f", gps.longitude);
        printKv(3, 4, kColWhite, "ALT : %.0fm", gps.altitudeM);
    } else {
        printKv(3, 1, gps.maxSnr > 0 ? kColAmber : kColDim,
                "SNR : %udB F:%u",
                static_cast<unsigned>(gps.maxSnr),
                static_cast<unsigned>(gps.fixMode));
        printKv(3, 2, gps.badChecksumCount > 0 ? kColRed : kColTextDim,
                "NMEA: %lu E:%lu",
                static_cast<unsigned long>(gps.rxSentences),
                static_cast<unsigned long>(gps.badChecksumCount));
        if (gps.hasTime) {
            printKv(3, 3, kColCyan, "UTC : %02u:%02u:%02u",
                    static_cast<unsigned>(gps.utcHour),
                    static_cast<unsigned>(gps.utcMin),
                    static_cast<unsigned>(gps.utcSec));
        } else {
            printKv(3, 3, kColTextDim, "PORT: %d/%d",
                    gps.activeRxPin, gps.activeTxPin);
        }
        printKv(3, 4, kColTextDim, "BYTE: %lu",
                static_cast<unsigned long>(gps.rxBytes));
    }
}

// =============================================================================
// Thanh đáy chung cho các chế độ phụ (2/4, 3/4, 4/4)
// =============================================================================

void S3DashboardUI::drawSubPageBottomBar(const S3DebugViewData &debugData, const S3MapWifiSync &wifiSync) {
    auto drawBtn = [&](int16_t x, int16_t w, const char *label, uint16_t borderCol, uint16_t txtCol, uint16_t bgCol) {
        _gfx->fillRoundRect(x, kSubBarY, w, kSubBarH, 5, bgCol);
        _gfx->drawRoundRect(x, kSubBarY, w, kSubBarH, 5, borderCol);
        _gfx->setTextSize(1);
        _gfx->setTextColor(txtCol);
        int16_t tw = static_cast<int16_t>(strlen(label) * 6);
        _gfx->setCursor(x + (w - tw) / 2, kSubBarY + (kSubBarH - 8) / 2);
        _gfx->print(label);
    };

    drawBtn(kSubHudX, kSubHudW, "< HUD", kColBlue, kColWhite, kColPodBg);

    if (_screenMode == S3ScreenMode::MAP_GPS) {
        drawBtn(kSubAct1X, kSubAct1W, "RECENTER", kColCyan, kColCyan, kColPodBg);
        drawBtn(kSubAct2X, kSubAct2W, "CLR TRK", kColBorder, kColWhite, kColPodBg);

        bool syncOn = wifiSync.isActive();
        const char *syncLbl = !syncOn ? "WIFI SYNC"
                            : (wifiSync.getState() == S3WifiSyncState::CONNECTED ? "SYNC ON"
                            : (wifiSync.getState() == S3WifiSyncState::AP_PORTAL ? "AP SETUP" : "WIFI..."));
        uint16_t sCol = !syncOn ? kColBorder
                      : (wifiSync.getState() == S3WifiSyncState::CONNECTED ? kColGreen : kColAmber);
        drawBtn(kSubAct3X, kSubAct3W, syncLbl, sCol, syncOn ? sCol : kColWhite, kColPodBg);
    } else if (_screenMode == S3ScreenMode::FAULTS) {
        drawBtn(kSubAct1X, kSubAct1W, "READ DTC", kColCyan, kColCyan, kColPodBg);
        drawBtn(kSubAct2X, kSubAct2W, "READ FRZ", kColBorder, kColWhite, kColPodBg);
        drawBtn(kSubAct3X, kSubAct3W, _clearConfirmActive ? "OK CLEAR?" : "CLR DTC",
                _clearConfirmActive ? kColRed : kColAmber,
                _clearConfirmActive ? kColYellow : kColAmber,
                _clearConfirmActive ? kColRedBg : kColPodBg);
    } else if (_screenMode == S3ScreenMode::DEBUG) {
        drawBtn(kSubAct1X, kSubAct1W, debugData.paused ? "RESUME" : "PAUSE",
                debugData.paused ? kColAmber : kColCyan,
                debugData.paused ? kColYellow : kColCyan,
                kColPodBg);
        drawBtn(kSubAct2X, kSubAct2W, "CLR LOG", kColBorder, kColWhite, kColPodBg);
        drawBtn(kSubAct3X, kSubAct3W, "PING 03", kColBlue, kColWhite, kColPodBg);
    }

    drawMoreButton(kMoreBtnX, kSubBarY, kMoreBtnW, kSubBarH);
}

void S3DashboardUI::drawCityPickerModal(const S3MapService &mapService) {
    _gfx->fillRoundRect(kCityModalX, kCityModalY, kCityModalW, kCityModalH, 8, kColPodBg);
    _gfx->drawRoundRect(kCityModalX, kCityModalY, kCityModalW, kCityModalH, 8, kColCyan);
    _gfx->fillRoundRect(kCityModalX + 1, kCityModalY + 1, kCityModalW - 2, 24, 6, kColPodHdr);

    _gfx->setTextSize(1);
    _gfx->setTextColor(kColCyan);
    _gfx->setCursor(kCityModalX + 12, kCityModalY + 9);
    _gfx->print("CHON TINH / THANH PHO VIET NAM");

    _gfx->fillRoundRect(kCityCloseX, kCityCloseY, kCityCloseW, kCityCloseH, 4, kColRedBg);
    _gfx->drawRoundRect(kCityCloseX, kCityCloseY, kCityCloseW, kCityCloseH, 4, kColRed);
    _gfx->setTextColor(kColWhite);
    _gfx->setCursor(kCityCloseX + 16, kCityCloseY + 6);
    _gfx->print("CLOSE");

    size_t count = S3MapService::getCityCount();
    size_t curIdx = mapService.getCurrentCityIndex();
    for (size_t i = 0; i < count; i++) {
        const S3MapCity *c = S3MapService::getCity(i);
        if (c == nullptr) {
            continue;
        }
        int col = (i < 8) ? 0 : 1;
        int row = static_cast<int>(i % 8);
        int16_t cx = (col == 0) ? kCityCol0X : kCityCol1X;
        int16_t cy = kCityListY + static_cast<int16_t>(row) * kCityRowStep;
        bool active = (i == curIdx);

        _gfx->fillRoundRect(cx, cy, kCityCellW, kCityCellH, 4, active ? kColPodHdr : kColBg);
        _gfx->drawRoundRect(cx, cy, kCityCellW, kCityCellH, 4, active ? kColCyan : kColBorder);
        _gfx->setTextColor(active ? kColCyan : kColWhite);
        _gfx->setCursor(cx + 8, cy + 8);
        _gfx->print(c->name);
    }
}

void S3DashboardUI::drawFreezeModal(const CanDashboardModel &model) {
    _gfx->fillRoundRect(46, 34, 388, 252, 8, kColPodBg);
    _gfx->drawRoundRect(46, 34, 388, 252, 8, kColCyan);
    _gfx->fillRoundRect(47, 35, 386, 26, 6, kColPodHdr);

    _gfx->setTextSize(2);
    _gfx->setTextColor(kColCyan);
    _gfx->setCursor(66, 40);
    _gfx->print("FREEZE FRAME");

    const FreezeFrameData &ff = model.freezeFrame;
    if (!ff.valid) {
        _gfx->setTextSize(2);
        _gfx->setTextColor(kColTextDim);
        _gfx->setCursor(150, 124);
        _gfx->print("NO DATA");
    } else {
        _gfx->setTextSize(2);
        _gfx->setTextColor(kColAmber);
        _gfx->setCursor(70, 80);
        _gfx->printf("DTC: %s", ff.dtc[0] ? ff.dtc : "NONE");

        _gfx->setTextSize(1);
        _gfx->setTextColor(kColWhite);
        _gfx->setCursor(70, 114);
        _gfx->printf("RPM  : %u rpm", static_cast<unsigned>(ff.rpm));
        _gfx->setCursor(70, 134);
        _gfx->printf("SPD  : %u km/h", static_cast<unsigned>(ff.speed));
        _gfx->setCursor(70, 154);
        _gfx->printf("ECT  : %d C", ff.ect);
        _gfx->setCursor(70, 174);
        _gfx->printf("TPS  : %u %%", static_cast<unsigned>(ff.tps));
        _gfx->setCursor(70, 194);
        _gfx->printf("MAP  : %u kPa", static_cast<unsigned>(ff.map));
    }

    _gfx->fillRoundRect(kModalRefreshX, kModalRefreshY, kModalRefreshW, kModalRefreshH, 5, kColPodHdr);
    _gfx->drawRoundRect(kModalRefreshX, kModalRefreshY, kModalRefreshW, kModalRefreshH, 5, kColCyan);
    _gfx->setTextSize(1);
    _gfx->setTextColor(kColCyan);
    _gfx->setCursor(kModalRefreshX + 44, kModalRefreshY + 12);
    _gfx->print("READ");

    _gfx->fillRoundRect(kModalCloseX, kModalCloseY, kModalCloseW, kModalCloseH, 5, kColPodHdr);
    _gfx->drawRoundRect(kModalCloseX, kModalCloseY, kModalCloseW, kModalCloseH, 5, kColRed);
    _gfx->setTextColor(kColWhite);
    _gfx->setCursor(kModalCloseX + 42, kModalCloseY + 12);
    _gfx->print("CLOSE");
}

void S3DashboardUI::drawInfoModal(const CanDashboardModel &model, const S3GpsData &gps,
                                  const S3MapService &mapService, bool espNowConnected,
                                  uint8_t espNowChannel, uint32_t lastEspNowRxMs) {
    _gfx->fillRoundRect(46, 34, 388, 252, 8, kColPodBg);
    _gfx->drawRoundRect(46, 34, 388, 252, 8, kColCyan);
    _gfx->fillRoundRect(47, 35, 386, 26, 6, kColPodHdr);

    _gfx->setTextSize(2);
    _gfx->setTextColor(kColCyan);
    _gfx->setCursor(66, 40);
    _gfx->print("SYSTEM & CAN INFO");

    _gfx->setTextSize(1);
    _gfx->setTextColor(espNowConnected ? kColGreen : kColRed);
    _gfx->setCursor(66, 72);
    if (espNowConnected) {
        _gfx->printf("ESP-NOW : CH%u CONNECTED (RX=%lu, Drop=%lu)",
                     static_cast<unsigned>(espNowChannel),
                     static_cast<unsigned long>(model.espNowRxCount),
                     static_cast<unsigned long>(model.espNowDropped));
    } else {
        uint32_t age = (lastEspNowRxMs > 0) ? ((millis() - lastEspNowRxMs) / 1000UL) : (millis() / 1000UL);
        _gfx->printf("ESP-NOW : CH%u NO LINK (%lus)",
                     static_cast<unsigned>(espNowChannel),
                     static_cast<unsigned long>(age));
    }

    _gfx->setTextColor(kColWhite);
    _gfx->setCursor(66, 92);
    _gfx->printf("READER  : %s | %lu kbps | %s",
                 espNowConnected ? HondaCan::stateToString(model.readerBusState) : "OFFLINE",
                 static_cast<unsigned long>(model.readerBitrate) / 1000UL,
                 (model.readerMode == CanMode::NORMAL) ? "NORMAL" : "LISTEN");

    _gfx->setCursor(66, 112);
    _gfx->printf("CAN BUS : %lu frames | %lu fps | %u IDs",
                 static_cast<unsigned long>(model.readerRxCount),
                 static_cast<unsigned long>(model.fps),
                 static_cast<unsigned>(model.uniqueIdCount));

    _gfx->setTextColor(kColCyan);
    _gfx->setCursor(66, 134);
    _gfx->printf("PEAKS   : %u rpm | %u km/h | ECT %dC",
                 static_cast<unsigned>(model.maxRpm),
                 static_cast<unsigned>(model.maxSpeed),
                 model.hasMaxEct ? model.maxEct : 0);

    _gfx->setCursor(66, 154);
    if (model.hasVoltRange) {
        _gfx->printf("BATTERY : %.1fV - %.1fV", model.minVolt, model.maxVolt);
    } else {
        _gfx->print("BATTERY : --");
    }

    _gfx->setTextColor(gps.hasFix ? kColGreen : kColAmber);
    _gfx->setCursor(66, 174);
    _gfx->printf("GPS     : %s | RX%d/TX%d | SAT=%u | NMEA=%lu",
                 gps.hasFix ? "3D FIX" : (gps.connected ? "NO FIX" : "OFFLINE"),
                 gps.activeRxPin,
                 gps.activeTxPin,
                 static_cast<unsigned>(gps.satellites),
                 static_cast<unsigned long>(gps.rxSentences));

    _gfx->setTextColor(model.dtcCount > 0 ? kColAmber : kColGreen);
    _gfx->setCursor(66, 196);
    _gfx->printf("DTCs    : %u stored (%u pending) | SD=%s",
                 static_cast<unsigned>(model.dtcCount),
                 static_cast<unsigned>(model.pendingDtcCount),
                 mapService.isSdMounted() ? "OK" : "NO");

    _gfx->fillRoundRect(kModalCloseX, kModalCloseY, kModalCloseW, kModalCloseH, 5, kColPodHdr);
    _gfx->drawRoundRect(kModalCloseX, kModalCloseY, kModalCloseW, kModalCloseH, 5, kColRed);
    _gfx->setTextColor(kColWhite);
    _gfx->setCursor(kModalCloseX + 42, kModalCloseY + 12);
    _gfx->print("CLOSE");
}

void S3DashboardUI::drawToastOverlay() {
    if (_toastMsg[0] == '\0') {
        return;
    }
    if (static_cast<int32_t>(millis() - _toastUntilMs) >= 0) {
        _toastMsg[0] = '\0';
        return;
    }

    _gfx->setTextSize(1);
    int16_t tw = static_cast<int16_t>(strlen(_toastMsg) * 6);
    int16_t bw = tw + 24;
    if (bw > 440) bw = 440;
    int16_t bx = (TFT_UI_WIDTH - bw) / 2;
    int16_t by = 36;

    _gfx->fillRoundRect(bx, by, bw, 22, 6, kColTopBar);
    _gfx->drawRoundRect(bx, by, bw, 22, 6, kColYellow);
    _gfx->setTextColor(kColYellow);
    _gfx->setCursor(bx + (bw - tw) / 2, by + 7);
    _gfx->print(_toastMsg);
}

#endif // ROLE_DISPLAY_S3
