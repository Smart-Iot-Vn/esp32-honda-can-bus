#include <Arduino.h>
#include "log.h"
#include "pin_config.h"

#if defined(ROLE_CAN_READER)
  #include "can/can_gateway.h"
#elif defined(ROLE_CAN_SIMULATOR)
  #include "sim/can_simulator_node.h"
#elif defined(ROLE_DISPLAY_NODE)
  #include "display/can_dashboard_node.h"
#elif defined(ROLE_DISPLAY_S3)
  #include "display_s3/s3_dashboard_node.h"
#endif

static const char *TAG = "Main";

#if defined(ROLE_CAN_READER)
// =============================================================================
// THIẾT BỊ 1: CAN BUS READER GATEWAY (ESP32-C3 SUPER MINI + SN65HVD230)
// VAI TRÒ: CẦU NỐI KHÔNG DÂY RAW (TWAI CAN BUS <-> ESP-NOW CHANNEL 2)
// =============================================================================
static CanGateway s_gateway;

void setup() {
    // Hạ xung nhịp CPU xuống 80MHz giúp chip chạy mát tối đa và giữ chuẩn APB 80MHz cho TWAI
    setCpuFrequencyMhz(80);

    Serial.begin(115200);
    unsigned long waitStart = millis();
    while (!Serial && (millis() - waitStart < 1500)) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    Serial.setTxTimeoutMs(10);

    LOG_I(TAG, "==================================================");
    LOG_I(TAG, "   CAN BUS RAW BRIDGE READER (NODE 1)             ");
    LOG_I(TAG, "   ROLE: ROLE_CAN_READER (ESP32-C3 Super Mini)    ");
    LOG_I(TAG, "   BUILD: %s %s", __DATE__, __TIME__);
    LOG_I(TAG, "   CPU FREQUENCY: %lu MHz | ESP-NOW CH: %u        ",
          (unsigned long)getCpuFrequencyMhz(), (unsigned)ESPNOW_CAN_CHANNEL);
    LOG_I(TAG, "   PIN CONFIG: CAN_RX=GPIO %d, CAN_TX=GPIO %d     ",
          PIN_CAN_RX, PIN_CAN_TX);
    LOG_I(TAG, "==================================================");

    s_gateway.begin();
}

void loop() {
    s_gateway.update();
    vTaskDelay(pdMS_TO_TICKS(2));
}

#elif defined(ROLE_CAN_SIMULATOR)
// =============================================================================
// THIẾT BỊ MÔ PHỎNG: CAN READER SIMULATOR (ESP32-C3 SUPER MINI -> ESP-NOW CH2)
// VAI TRÒ: GIẢ LẬP DỮ LIỆU HONDA SH350i / OBD-II PHÁT QUA ESP-NOW NHƯ NODE 1
// =============================================================================
static CanSimulatorNode s_simulator;

void setup() {
    // Giữ xung nhịp 80MHz giống Node 1 thực tế giúp ESP32-C3 chạy mát ổn định
    setCpuFrequencyMhz(80);

    Serial.begin(115200);
    unsigned long waitStart = millis();
    while (!Serial && (millis() - waitStart < 1500)) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    Serial.setTxTimeoutMs(10);

    LOG_I(TAG, "==================================================");
    LOG_I(TAG, "   CAN READER SIMULATOR (ESP32-C3 SUPER MINI)     ");
    LOG_I(TAG, "   ROLE: ROLE_CAN_SIMULATOR | ESP-NOW CH: %u      ", (unsigned)ESPNOW_CAN_CHANNEL);
    LOG_I(TAG, "   CPU FREQUENCY: %lu MHz | LED=GPIO %d | BTN=%d  ",
          (unsigned long)getCpuFrequencyMhz(), PIN_LED_STATUS, PIN_BUTTON_BOOT);
    LOG_I(TAG, "==================================================");

    s_simulator.begin();
}

void loop() {
    s_simulator.update();
    vTaskDelay(pdMS_TO_TICKS(s_simulator.getRecommendedLoopDelayMs()));
}

#elif defined(ROLE_DISPLAY_NODE)
// =============================================================================
// THIẾT BỊ 2: CAN DASHBOARD DISPLAY (IDEASPARK ESP32 + OLED 0.96" SSD1306)
// VAI TRÒ: TIẾP NHẬN CANPacket RAW QUA ESP-NOW CH2, LOG SNIFFER & HIỂN THỊ OLED
// =============================================================================
static CanDashboardNode s_dashboardNode;

void setup() {
    Serial.begin(115200);
    vTaskDelay(pdMS_TO_TICKS(300));

    LOG_I(TAG, "==================================================");
    LOG_I(TAG, "   CAN BUS WIRELESS DASHBOARD (NODE 2)            ");
    LOG_I(TAG, "   ROLE: ROLE_DISPLAY_NODE (ESP32 + OLED 0.96\")  ");
    LOG_I(TAG, "   BUILD: %s %s", __DATE__, __TIME__);
    LOG_I(TAG, "   ESP-NOW CH: %u | OLED SDA=%d, SCL=%d           ",
          (unsigned)ESPNOW_CAN_CHANNEL, PIN_OLED_SDA, PIN_OLED_SCL);
    LOG_I(TAG, "==================================================");

    s_dashboardNode.begin();
}

void loop() {
    s_dashboardNode.update();
    vTaskDelay(pdMS_TO_TICKS(2));
}

#elif defined(ROLE_DISPLAY_S3)
// =============================================================================
// THIẾT BỊ 3: CAN DASHBOARD 3.5" 480x320 (ESP32-S3 JC3248W535 + TOUCH)
// VAI TRÒ: NHẬN CANPacket RAW QUA ESP-NOW CH2, GIẢI MÃ & HIỂN THỊ HUD 480x320
// =============================================================================
static S3DashboardNode s_s3Dashboard;

void setup() {
    Serial.begin(115200);
    unsigned long waitStart = millis();
    while (!Serial && (millis() - waitStart < 1200)) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    LOG_I(TAG, "==================================================");
    LOG_I(TAG, "   CAN BUS S3 3.5\" DASHBOARD (NODE 3)             ");
    LOG_I(TAG, "   ROLE: ROLE_DISPLAY_S3 (%s)                     ", BOARD_NAME);
    LOG_I(TAG, "   ESP-NOW CH: %u | UI: %dx%d Landscape           ",
          (unsigned)ESPNOW_CAN_CHANNEL, TFT_UI_WIDTH, TFT_UI_HEIGHT);
    LOG_I(TAG, "==================================================");

    s_s3Dashboard.begin();
}

void loop() {
    s_s3Dashboard.update();
    vTaskDelay(pdMS_TO_TICKS(2));
}

#else
void setup() {
    Serial.begin(115200);
    LOG_E(TAG, "Vui lòng cấu hình cờ -DROLE_CAN_READER hoặc -DROLE_DISPLAY_NODE!");
}

void loop() {
    vTaskDelay(pdMS_TO_TICKS(1000));
}
#endif
