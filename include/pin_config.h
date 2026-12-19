#pragma once

#if defined(ROLE_CAN_READER)
  // =========================================================================
  // THIẾT BỊ 1: ESP32-C3 Super Mini + SN65HVD230 (CAN Bus Reader Gateway)
  // =========================================================================
  #define PIN_LED_BUILTIN  8
  #define PIN_LED_STATUS   8
  #define PIN_BUTTON_BOOT  9

  // CAN Transceiver (SN65HVD230)
  // PIN_CAN_RX -> Chân R / CRX (Pin 4) của SN65HVD230
  // PIN_CAN_TX -> Chân D / CTX (Pin 1) của SN65HVD230
  #define PIN_CAN_RX       4
  #define PIN_CAN_TX       5

#elif defined(ROLE_CAN_SIMULATOR)
  // =========================================================================
  // THIẾT BỊ MÔ PHỎNG: ESP32-C3 Super Mini (CAN Reader Simulator -> ESP-NOW)
  // =========================================================================
  #define PIN_LED_BUILTIN  8
  #define PIN_LED_STATUS   8
  #define PIN_BUTTON_BOOT  9

#elif defined(ROLE_ECU_READER)
  // =========================================================================
  // LEGACY: ESP32-C3 Super Mini (K-Line ECU Gateway Node)
  // =========================================================================
  #define PIN_LED_BUILTIN  8
  #define PIN_LED_STATUS   8
  #define PIN_BUTTON_BOOT  9

  #define PIN_KLINE_RX     4
  #define PIN_KLINE_TX     5

  #define PIN_OLED_SDA     0
  #define PIN_OLED_SCL     1

#elif defined(ROLE_DISPLAY_NODE)
  // =========================================================================
  // THIẾT BỊ 2: ESP32 WROOM (Display Dashboard Node - OLED 1.3")
  // =========================================================================
  #define PIN_LED_BUILTIN  2
  #define PIN_LED_STATUS   2
  #define PIN_BUTTON_BOOT  0

  // Màn hình OLED 0.96" I2C (SSD1306 - VCC 3.3V)
  #define PIN_OLED_SDA     21
  #define PIN_OLED_SCL     22

#elif defined(ROLE_DISPLAY_S3)
  // =========================================================================
  // THIẾT BỊ 3: ESP32-S3 3.5" 480x320 (Guition JC3248W535 / Sunton S3)
  // =========================================================================
  #define PIN_BUTTON_BOOT  0

  #if defined(BOARD_SUNTON_S3)
    #define BOARD_NAME          "Sunton ESP32-S3-3248S035C"
    #define PIN_TFT_CS          45
    #define PIN_TFT_DC          48
    #define PIN_TFT_MOSI        13
    #define PIN_TFT_SCK         12
    #define PIN_TFT_BL          1
    #define PIN_TFT_RST         -1

    #define PIN_TOUCH_I2C_SDA   4
    #define PIN_TOUCH_I2C_SCL   8
    #define PIN_TOUCH_INT       3
    #define PIN_TOUCH_RST       2

    // MicroSD SPI (Sunton S3 chia sẻ SPI bus hoặc không dùng)
    #define PIN_SD_CS           10
    #define PIN_SD_MOSI         11
    #define PIN_SD_SCK          12
    #define PIN_SD_MISO         13

    // I2S Amplifier (nếu có)
    #define PIN_I2S_LRCK        2
    #define PIN_I2S_BCLK        42
    #define PIN_I2S_DOUT        41
  #else
    #define BOARD_NAME          "Guition JC3248W535 (ESP32-S3 3.5\")"
    #define PIN_TFT_QSPI_CS     45
    #define PIN_TFT_QSPI_SCK    47
    #define PIN_TFT_QSPI_D0     21
    #define PIN_TFT_QSPI_D1     48
    #define PIN_TFT_QSPI_D2     40
    #define PIN_TFT_QSPI_D3     39
    #define PIN_TFT_BL          1
    #define PIN_TFT_RST         -1

    #define PIN_TOUCH_I2C_SDA   4
    #define PIN_TOUCH_I2C_SCL   8
    #define PIN_TOUCH_INT       3
    #define PIN_TOUCH_RST       -1

    // MicroSD Card Slot (SPI riêng trên Guition JC3248W535)
    #define PIN_SD_CS           10
    #define PIN_SD_MOSI         11
    #define PIN_SD_SCK          12
    #define PIN_SD_MISO         13

    // Loa NS4168 I2S trên Guition JC3248W535 (kéo LOW để tắt tiếng rè khi không phát audio)
    #define PIN_I2S_LRCK        2
    #define PIN_I2S_BCLK        42
    #define PIN_I2S_DOUT        41
  #endif

  // GPS Module UART: Mặc định jack 4-pin P1 cạnh USB-C (TXD=GPIO43, RXD=GPIO44; USB CDC dùng GPIO19/20)
  #define PIN_GPS_RX            44   // P1 RXD (nối với TX của module GPS)
  #define PIN_GPS_TX            43   // P1 TXD (nối với RX của module GPS)
  #define PIN_GPS_ALT_RX        18   // Cổng phụ P3/P4 (dự phòng khi auto-probe)
  #define PIN_GPS_ALT_TX        17
  #define GPS_UART_BAUD         9600

  #define TFT_NATIVE_WIDTH      320
  #define TFT_NATIVE_HEIGHT     480
  #define TFT_UI_WIDTH          480
  #define TFT_UI_HEIGHT         320

#else
  // Cấu hình mặc định
  #define PIN_LED_BUILTIN  8
  #define PIN_LED_STATUS   8
  #define PIN_BUTTON_BOOT  9
  #define PIN_CAN_RX       4
  #define PIN_CAN_TX       5
  #define PIN_OLED_SDA     21
  #define PIN_OLED_SCL     22
#endif

#ifndef LED_BUILTIN
  #define LED_BUILTIN PIN_LED_BUILTIN
#endif
