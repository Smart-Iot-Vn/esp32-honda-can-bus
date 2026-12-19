#include "can_dashboard_node.h"

#if defined(ROLE_DISPLAY_NODE)

#include "log.h"
#include "espnow_security_helper.h"

static const char *TAG = "CanDashboard";

CanDashboardNode::CanDashboardNode()
    : _dashboard(PIN_OLED_SDA, PIN_OLED_SCL),
      _initialized(false),
      _lastRxActivityMs(0),
      _lastButtonPollMs(0),
      _btnLastRaw(HIGH),
      _btnPressed(false),
      _btnLongHandled(false),
      _btnPressStartMs(0),
      _serialBuf{0},
      _serialLen(0) {
}

CanDashboardNode::~CanDashboardNode() {
    end();
}

bool CanDashboardNode::begin() {
    end();

    pinMode(PIN_LED_STATUS, OUTPUT);
    digitalWrite(PIN_LED_STATUS, LOW); // ESP32 WROOM LED thường Active HIGH
    pinMode(PIN_BUTTON_BOOT, INPUT_PULLUP);

    if (!_dashboard.begin()) {
        LOG_W(TAG, "Khởi tạo OLED 0.96\" chưa thành công (SDA=%d, SCL=%d), tiếp tục chạy không màn hình.",
              PIN_OLED_SDA, PIN_OLED_SCL);
    }

    if (!EspNowSecurityHelper::beginSecuredNode(_espNow, CanNodeRole::DISPLAY_OLED, ESPNOW_CAN_CHANNEL, WIFI_POWER_11dBm)) {
        LOG_E(TAG, "Khởi tạo ESP-NOW Channel %u thất bại!", static_cast<unsigned>(ESPNOW_CAN_CHANNEL));
    } else {
        LOG_I(TAG, "ESP-NOW Receiver sẵn sàng trên Channel %u (Sec=%s).",
              static_cast<unsigned>(_espNow.getChannel()),
              _espNow.isSecurityEnabled() ? "ON" : "OFF");
    }

    _espNow.onPacket([this](const CanPacket &packet) {
        _lastRxActivityMs = millis();
        _decoder.processPacket(packet, _espNow.getPacketsDropped());
        _sniffer.handlePacket(packet);
    });

    _sniffer.begin(&_espNow, &_decoder, &_dashboard);
    _initialized = true;
    return true;
}

void CanDashboardNode::end() {
    if (_initialized) {
        _espNow.end();
        _dashboard.end();
        digitalWrite(PIN_LED_STATUS, LOW);
        _initialized = false;
    }
}

void CanDashboardNode::update() {
    if (!_initialized) {
        return;
    }

    uint32_t now = millis();

    // 1. Rút hàng đợi ESP-NOW RX an toàn trên luồng chính
    _espNow.update();

    // Cập nhật lại now sau _espNow.update() để không bị lệch millis() so với processPacket()
    now = millis();

    // 2. Cập nhật bộ đếm FPS, timeout tốc độ & trạng thái kết nối
    _decoder.update(now);

    // 3. Cập nhật Sniffer / OBD-II poller (nếu bật)
    _sniffer.update();

    // 4. Nút BOOT (GPIO 0) đổi trang hiển thị OLED & đọc lệnh Serial
    handleButton(now);
    handleSerialInput();

    // 5. Render giao diện OLED 0.96"
    bool connected = _espNow.isConnected(2500);
    _dashboard.update(_decoder, connected, _espNow.getChannel());

    // 6. LED báo trạng thái
    updateLed(now);
}

void CanDashboardNode::handleButton(uint32_t now) {
    if (now - _lastButtonPollMs < kButtonPollMs) {
        return;
    }
    _lastButtonPollMs = now;

    bool raw = (digitalRead(PIN_BUTTON_BOOT) == HIGH);

    // Phát hiện cạnh nhấn xuống (Active LOW)
    if (_btnLastRaw && !raw) {
        _btnPressed = true;
        _btnLongHandled = false;
        _btnPressStartMs = now;
    }

    if (_btnPressed && !raw && !_btnLongHandled && (now - _btnPressStartMs >= kLongPressMs)) {
        _btnLongHandled = true;
        handleLongPress();
    }

    // Nhả nút trước ngưỡng long press -> đổi trang hiển thị (Show More)
    if (_btnPressed && raw) {
        if (!_btnLongHandled && (now - _btnPressStartMs >= kButtonPollMs)) {
            _dashboard.cyclePage();
        }
        _btnPressed = false;
    }

    _btnLastRaw = raw;
}

void CanDashboardNode::handleLongPress() {
    switch (_dashboard.getPage()) {
        case DashboardPage::PEAK_TRIP:
            _decoder.resetTripStats();
            _dashboard.showToast("PEAKS RESET!", 1100);
            LOG_I(TAG, "BOOT nhấn giữ -> Đã reset Peak & Trip stats.");
            break;

        case DashboardPage::LIVE_CAN:
            _decoder.reset();
            _dashboard.showToast("IDS CLEARED!", 1100);
            LOG_I(TAG, "BOOT nhấn giữ -> Đã xóa bảng CAN IDs.");
            break;

        default:
            _dashboard.setPage(DashboardPage::HUD_MAIN);
            _dashboard.showToast("1/4: HUD", 800);
            break;
    }
}

void CanDashboardNode::handleSerialInput() {
    while (Serial.available() > 0) {
        int ch = Serial.read();
        if (ch < 0) {
            break;
        }

        if (ch == '\r' || ch == '\n') {
            if (_serialLen > 0) {
                _serialBuf[_serialLen] = '\0';
                if (!EspNowSecurityHelper::handleSerialCommand(_espNow, _serialBuf)) {
                    _sniffer.handleSerialCommand(_serialBuf);
                }
                _serialLen = 0;
            }
        } else if (ch == '\b' || ch == 0x7F) {
            if (_serialLen > 0) {
                _serialLen--;
            }
        } else if (ch >= 0x20 && ch <= 0x7E) {
            if (_serialLen < sizeof(_serialBuf) - 1) {
                _serialBuf[_serialLen++] = static_cast<char>(ch);
            }
        }
    }
}

void CanDashboardNode::updateLed(uint32_t now) {
    if (_lastRxActivityMs > 0 && (now - _lastRxActivityMs < 100)) {
        digitalWrite(PIN_LED_STATUS, HIGH);
    } else if (_espNow.isConnected(2500)) {
        digitalWrite(PIN_LED_STATUS, (now % 1500 < 50) ? HIGH : LOW);
    } else {
        digitalWrite(PIN_LED_STATUS, LOW);
    }
}

#endif // ROLE_DISPLAY_NODE
