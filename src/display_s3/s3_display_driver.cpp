#include "s3_display_driver.h"

#if defined(ROLE_DISPLAY_S3)

#include <Wire.h>
#include <esp_heap_caps.h>
#include "log.h"

static const char *TAG = "S3Display";

namespace {

class CanvasPSRAM : public Arduino_Canvas {
public:
    CanvasPSRAM(int16_t w, int16_t h, Arduino_G *output,
                int16_t outputX = 0, int16_t outputY = 0, uint8_t r = 1)
        : Arduino_Canvas(w, h, output, outputX, outputY, r) {}

    bool begin(int32_t speed = GFX_NOT_DEFINED) override {
        if ((speed != GFX_SKIP_OUTPUT_BEGIN) && (_output != nullptr)) {
            if (!_output->begin(speed)) {
                return false;
            }
        }
        if (_framebuffer == nullptr) {
            size_t sizeBytes = static_cast<size_t>(WIDTH) * static_cast<size_t>(HEIGHT) * 2U;
            _framebuffer = static_cast<uint16_t *>(
                heap_caps_aligned_alloc(16, sizeBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
            );
            if (_framebuffer == nullptr) {
                _framebuffer = static_cast<uint16_t *>(ps_malloc(sizeBytes));
            }
            if (_framebuffer == nullptr) {
                _framebuffer = static_cast<uint16_t *>(aligned_alloc(16, sizeBytes));
            }
            if (_framebuffer == nullptr) {
                LOG_E(TAG, "Khong the cap phat Framebuffer %u bytes tren PSRAM!",
                      static_cast<unsigned>(sizeBytes));
                return false;
            }
            LOG_I(TAG, "Da cap phat Framebuffer %u bytes tren PSRAM.",
                  static_cast<unsigned>(sizeBytes));
        }
        return true;
    }
};

} // namespace

S3DisplayDriver::S3DisplayDriver()
    : _bus(nullptr),
      _panel(nullptr),
      _canvas(nullptr),
      _touchType(S3TouchType::NONE),
      _touchI2cAddr(0),
      _rotation(1),
      _brightness(230),
      _initialized(false),
      _touchInitialized(false) {
}

S3DisplayDriver::~S3DisplayDriver() {
    end();
}

bool S3DisplayDriver::begin(uint8_t rotation) {
    end();

    _rotation = (rotation == 3) ? 3 : 1;

    pinMode(PIN_TFT_BL, OUTPUT);
    setBrightness(_brightness);

#if defined(BOARD_SUNTON_S3)
    _bus = new Arduino_ESP32SPI(PIN_TFT_DC, PIN_TFT_CS, PIN_TFT_SCK, PIN_TFT_MOSI, GFX_NOT_DEFINED);
    if (_bus != nullptr) {
        _panel = new Arduino_ST7796(_bus, PIN_TFT_RST, 0, true /* IPS */,
                                    TFT_NATIVE_WIDTH, TFT_NATIVE_HEIGHT);
    }
#else
    _bus = new Arduino_ESP32QSPI(
        PIN_TFT_QSPI_CS,
        PIN_TFT_QSPI_SCK,
        PIN_TFT_QSPI_D0,
        PIN_TFT_QSPI_D1,
        PIN_TFT_QSPI_D2,
        PIN_TFT_QSPI_D3
    );
    if (_bus != nullptr) {
        _panel = new Arduino_AXS15231B(_bus, PIN_TFT_RST, 0, false /* IPS */,
                                       TFT_NATIVE_WIDTH, TFT_NATIVE_HEIGHT);
    }
#endif

    if (_bus == nullptr || _panel == nullptr) {
        LOG_E(TAG, "Khong du heap tao driver man hinh %s!", BOARD_NAME);
        end();
        return false;
    }

    _canvas = new CanvasPSRAM(TFT_NATIVE_WIDTH, TFT_NATIVE_HEIGHT, _panel, 0, 0, _rotation);
    if (_canvas == nullptr || !_canvas->begin()) {
        LOG_E(TAG, "Khoi tao CanvasPSRAM that bai (%s)!", BOARD_NAME);
        end();
        return false;
    }

    _canvas->fillScreen(BLACK);
    _canvas->flush();
    _initialized = true;

    LOG_I(TAG, "Khoi tao LCD %s thanh cong (%dx%d Landscape, rot=%u).",
          BOARD_NAME,
          _canvas->width(),
          _canvas->height(),
          static_cast<unsigned>(_rotation));

    initTouch();
    return true;
}

void S3DisplayDriver::end() {
    if (_canvas != nullptr) {
        delete _canvas;
        _canvas = nullptr;
    }
    if (_panel != nullptr) {
        delete _panel;
        _panel = nullptr;
    }
    if (_bus != nullptr) {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdelete-non-virtual-dtor"
        delete _bus;
#pragma GCC diagnostic pop
        _bus = nullptr;
    }
    _initialized = false;
    _touchInitialized = false;
}

void S3DisplayDriver::flush() {
    if (_initialized && _canvas != nullptr) {
        _canvas->flush();
    }
}

void S3DisplayDriver::setBrightness(uint8_t level) {
    _brightness = level;
    analogWrite(PIN_TFT_BL, _brightness);
}

void S3DisplayDriver::cycleBrightness() {
    if (_brightness >= 220) {
        setBrightness(130);
    } else if (_brightness >= 100) {
        setBrightness(55);
    } else {
        setBrightness(245);
    }
    LOG_I(TAG, "Do sang man hinh: %u/255", static_cast<unsigned>(_brightness));
}

void S3DisplayDriver::flipRotation() {
    _rotation = (_rotation == 1) ? 3 : 1;
    if (_canvas != nullptr) {
        _canvas->setRotation(_rotation);
    }
    LOG_I(TAG, "Dao huong man hinh Landscape -> rot=%u", static_cast<unsigned>(_rotation));
}

const char *S3DisplayDriver::getTouchName() const {
    switch (_touchType) {
        case S3TouchType::AXS15231B: return "AXS15231B (0x3B)";
        case S3TouchType::GT911:     return "Goodix GT911";
        case S3TouchType::FT6336:    return "FocalTech FT6336 (0x38)";
        default:                     return "None";
    }
}

bool S3DisplayDriver::initTouch() {
    if (PIN_TOUCH_RST >= 0) {
        pinMode(PIN_TOUCH_RST, OUTPUT);
        digitalWrite(PIN_TOUCH_RST, LOW);
        vTaskDelay(pdMS_TO_TICKS(10));
        digitalWrite(PIN_TOUCH_RST, HIGH);
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    Wire.begin(PIN_TOUCH_I2C_SDA, PIN_TOUCH_I2C_SCL, 400000);
    Wire.setTimeOut(50);

    Wire.beginTransmission(0x3B);
    if (Wire.endTransmission() == 0) {
        _touchType = S3TouchType::AXS15231B;
        _touchI2cAddr = 0x3B;
        _touchInitialized = true;
        LOG_I(TAG, "Phat hien cam ung %s.", getTouchName());
        return true;
    }

    Wire.beginTransmission(0x5D);
    if (Wire.endTransmission() == 0) {
        _touchType = S3TouchType::GT911;
        _touchI2cAddr = 0x5D;
        _touchInitialized = true;
        LOG_I(TAG, "Phat hien cam ung %s (0x5D).", getTouchName());
        return true;
    }

    Wire.beginTransmission(0x14);
    if (Wire.endTransmission() == 0) {
        _touchType = S3TouchType::GT911;
        _touchI2cAddr = 0x14;
        _touchInitialized = true;
        LOG_I(TAG, "Phat hien cam ung %s (0x14).", getTouchName());
        return true;
    }

    Wire.beginTransmission(0x38);
    if (Wire.endTransmission() == 0) {
        _touchType = S3TouchType::FT6336;
        _touchI2cAddr = 0x38;
        _touchInitialized = true;
        LOG_I(TAG, "Phat hien cam ung %s.", getTouchName());
        return true;
    }

    LOG_W(TAG, "Khong phat hien chip cam ung I2C (SDA=%d, SCL=%d).",
          PIN_TOUCH_I2C_SDA, PIN_TOUCH_I2C_SCL);
    return false;
}

bool S3DisplayDriver::readAxs15231Touch(int32_t &x, int32_t &y) {
    uint8_t readCmd[8] = {0xB5, 0xAB, 0xA5, 0x5A, 0x00, 0x00, 0x00, 0x08};
    Wire.beginTransmission(0x3B);
    Wire.write(readCmd, sizeof(readCmd));
    if (Wire.endTransmission() != 0) {
        return false;
    }

    uint8_t buf[14] = {0};
    uint8_t count = Wire.requestFrom(static_cast<uint8_t>(0x3B), static_cast<uint8_t>(sizeof(buf)));
    if (count >= 6) {
        Wire.readBytes(buf, count);
        uint8_t points = buf[1];
        if (points > 0 && points <= 2 && buf[0] == 0) {
            x = ((buf[2] & 0x0F) << 8) | buf[3];
            y = ((buf[4] & 0x0F) << 8) | buf[5];
            return true;
        }
    }
    return false;
}

bool S3DisplayDriver::readGt911Touch(int32_t &x, int32_t &y) {
    Wire.beginTransmission(_touchI2cAddr);
    Wire.write(0x81);
    Wire.write(0x4E);
    if (Wire.endTransmission() != 0) {
        return false;
    }

    if (Wire.requestFrom(_touchI2cAddr, static_cast<uint8_t>(7)) < 7) {
        return false;
    }

    uint8_t status = Wire.read();
    uint8_t points = status & 0x0F;
    bool hit = false;
    if ((status & 0x80) && points > 0) {
        uint8_t xl = Wire.read();
        uint8_t xh = Wire.read();
        uint8_t yl = Wire.read();
        uint8_t yh = Wire.read();
        x = xl | (static_cast<int32_t>(xh) << 8);
        y = yl | (static_cast<int32_t>(yh) << 8);
        hit = true;
    }

    if (status & 0x80) {
        Wire.beginTransmission(_touchI2cAddr);
        Wire.write(0x81);
        Wire.write(0x4E);
        Wire.write(0x00);
        Wire.endTransmission();
    }
    return hit;
}

bool S3DisplayDriver::readFt6336Touch(int32_t &x, int32_t &y) {
    Wire.beginTransmission(_touchI2cAddr);
    Wire.write(0x02);
    if (Wire.endTransmission() != 0) {
        return false;
    }

    if (Wire.requestFrom(_touchI2cAddr, static_cast<uint8_t>(5)) < 5) {
        return false;
    }

    uint8_t points = Wire.read() & 0x0F;
    if (points > 0) {
        uint8_t xh = Wire.read();
        uint8_t xl = Wire.read();
        uint8_t yh = Wire.read();
        uint8_t yl = Wire.read();
        x = ((xh & 0x0F) << 8) | xl;
        y = ((yh & 0x0F) << 8) | yl;
        return true;
    }
    return false;
}

void S3DisplayDriver::mapRawToUi(int32_t rawX, int32_t rawY, int16_t &uiX, int16_t &uiY) const {
    int32_t sx = rawX;
    int32_t sy = rawY;
    if (_rotation == 1) {
        sx = rawY;
        sy = (TFT_NATIVE_WIDTH - 1) - rawX;
    } else {
        sx = (TFT_NATIVE_HEIGHT - 1) - rawY;
        sy = rawX;
    }

    if (sx < 0) sx = 0;
    if (sx >= TFT_UI_WIDTH) sx = TFT_UI_WIDTH - 1;
    if (sy < 0) sy = 0;
    if (sy >= TFT_UI_HEIGHT) sy = TFT_UI_HEIGHT - 1;

    uiX = static_cast<int16_t>(sx);
    uiY = static_cast<int16_t>(sy);
}

S3TouchPoint S3DisplayDriver::readTouch() {
    S3TouchPoint pt = {0, 0, 0, 0, false};
    if (!_touchInitialized) {
        return pt;
    }

    int32_t rx = 0;
    int32_t ry = 0;
    bool ok = false;

    switch (_touchType) {
        case S3TouchType::AXS15231B: ok = readAxs15231Touch(rx, ry); break;
        case S3TouchType::GT911:     ok = readGt911Touch(rx, ry); break;
        case S3TouchType::FT6336:    ok = readFt6336Touch(rx, ry); break;
        default: break;
    }

    if (ok) {
        pt.rawX = static_cast<int16_t>(rx);
        pt.rawY = static_cast<int16_t>(ry);
        mapRawToUi(rx, ry, pt.x, pt.y);
        pt.touched = true;
    }
    return pt;
}

#endif // ROLE_DISPLAY_S3
