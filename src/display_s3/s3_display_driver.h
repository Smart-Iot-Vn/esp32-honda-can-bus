#pragma once

#if defined(ROLE_DISPLAY_S3)

#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include "pin_config.h"

enum class S3TouchType : uint8_t {
    NONE = 0,
    AXS15231B = 1,
    GT911 = 2,
    FT6336 = 3
};

struct S3TouchPoint {
    int16_t x;
    int16_t y;
    int16_t rawX;
    int16_t rawY;
    bool    touched;
};

/**
 * @brief Driver màn hình 3.5" 480x320 (PSRAM Canvas) & cảm ứng I2C cho ESP32-S3.
 */
class S3DisplayDriver {
public:
    S3DisplayDriver();
    ~S3DisplayDriver();

    S3DisplayDriver(const S3DisplayDriver &) = delete;
    S3DisplayDriver &operator=(const S3DisplayDriver &) = delete;

    bool begin(uint8_t rotation = 1);
    void end();

    void flush();
    void setBrightness(uint8_t level);
    uint8_t getBrightness() const { return _brightness; }
    void cycleBrightness();

    void flipRotation();
    uint8_t getRotation() const { return _rotation; }

    Arduino_Canvas *getCanvas() { return _canvas; }
    bool isInitialized() const { return _initialized; }
    bool isTouchInitialized() const { return _touchInitialized; }
    S3TouchPoint readTouch();
    const char *getTouchName() const;

private:
    bool initTouch();
    bool readAxs15231Touch(int32_t &x, int32_t &y);
    bool readGt911Touch(int32_t &x, int32_t &y);
    bool readFt6336Touch(int32_t &x, int32_t &y);
    void mapRawToUi(int32_t rawX, int32_t rawY, int16_t &uiX, int16_t &uiY) const;

#if defined(BOARD_SUNTON_S3)
    Arduino_ESP32SPI  *_bus;
    Arduino_ST7796    *_panel;
#else
    Arduino_ESP32QSPI *_bus;
    Arduino_AXS15231B *_panel;
#endif
    Arduino_Canvas    *_canvas;

    S3TouchType _touchType;
    uint8_t     _touchI2cAddr;
    uint8_t     _rotation;
    uint8_t     _brightness;
    bool        _initialized;
    bool        _touchInitialized;
};

#endif // ROLE_DISPLAY_S3
