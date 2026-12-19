# TÀI LIỆU YÊU CẦU DỰ ÁN & KẾ HOẠCH TRIỂN KHAI
## Đọc Dữ Liệu CAN Bus (ESP32-C3 Super Mini + SN65HVD230) & Cầu Nối Không Dây RAW Bridge qua ESP-NOW

---

## 1. TỔNG QUAN HỆ THỐNG & ĐỊNH HƯỚNG KIẾN TRÚC (WIRELESS CAN RAW BRIDGE)

Dự án phát triển hệ thống đọc/bắt gói tin thời gian thực từ **CAN Bus** (xe máy/ô tô, chuẩn CAN 2.0A 11-bit & CAN 2.0B 29-bit) bằng **ESP32-C3 Super Mini** kết hợp module thu phát **SN65HVD230 (3.3V CAN Transceiver)**, truyền dữ liệu **RAW** không dây qua **ESP-NOW** đến **Dashboard Node** để phân tích và hiển thị.

> [!IMPORTANT]
> **Lộ trình ưu tiên triển khai:**
> - **Giai đoạn 1 (Trọng tâm hiện tại):** Tập trung hoàn thiện **Node 1 — CAN Reader (`can_reader`)** ổn định, chống treo, tự phục hồi Bus-Off và phát ESP-NOW RAW chuẩn xác.
> - **Giai đoạn 2 (Triển khai sau):** Phát triển/cập nhật **Node 2 — Dashboard Display (`can_dashboard_display`)** để nhận dữ liệu RAW, log/reverse-engineer CAN ID và hiển thị HUD.

### 1.1. Kiến trúc hệ thống & Vai trò từng Node
Kế thừa triết lý kiến trúc từ nhánh `esp32c3-supermini-kline`:

- **Thiết bị đọc (Node 1 — ESP32-C3 Super Mini + SN65HVD230):**
  - Đính cố định trên xe (có thể đổ keo/hộp kín chống nước), khó tháo ra cắm cáp nạp lại firmware thường xuyên.
  - **Tối ưu xung nhịp CPU 80MHz:** Cấu hình `board_build.f_cpu = 80000000L` và `setCpuFrequencyMhz(80)` giúp giảm nhiệt và tiết kiệm điện, đồng thời giữ đúng xung APB 80MHz chuẩn cho bộ điều khiển TWAI (CAN) tích hợp trên ESP32-C3.
  - **Thuần vai trò Cầu nối không dây RAW (Wireless RAW Bridge):** Node 1 **không** chứa logic giải mã cứng (DBC / OBD-II PID parsing). Nhiệm vụ của Node 1 gồm:
    1. Khởi tạo và duy trì bộ điều khiển **TWAI (CAN Controller)** nội của ESP32-C3 giao tiếp với **SN65HVD230**.
    2. Giám sát trạng thái bus liên tục (TWAI alerts), tự động phục hồi không chặn (non-blocking self-healing) khi xảy ra lỗi `BUS_OFF`, `ERR_PASS`, rút dây hoặc mất tín hiệu CAN.
    3. Đọc mọi khung tin CAN thô (`twai_message_t`: CAN ID, `extd`, `rtr`, `dlc`, `data[8]`) $\rightarrow$ Đóng gói nguyên vẹn thành `CanPacket` (`RAW_CAN_FRAME`) và phát broadcast qua **ESP-NOW**.
    4. Phát gói `HEARTBEAT_STATUS` định kỳ khi không có lưu lượng bus hoặc để báo trạng thái kết nối/sức khỏe bus (`BUS_OFF`, `RUNNING`, số gói/lỗi).
    5. Sử dụng thư viện chuyên dụng **[EspHondaCanBus](https://github.com/mvtcode/EspHondaCanBus)** (đồng bộ kiến trúc với `EspHondaKLine`).
  - **Sẵn sàng bắc cầu hai chiều (Bi-directional Passthrough — tùy chọn chế độ):**
    - Hỗ trợ chế độ `LISTEN_ONLY` (mặc định khi dò bus, an toàn tuyệt đối, không chèn ACK/gây nhiễu bus xe) và `NORMAL` (cho phép gửi khung CAN chủ động như OBD-II Request `0x7DF` khi nhận lệnh `SEND_RAW_CAN` từ Dashboard).

- **Thiết bị hiển thị (Node 2 — IdeaSpark ESP32 + OLED 0.96" SSD1306, Giai đoạn 2):**
  - Đặt trên ghi đông / bàn làm việc, tích hợp sẵn màn hình OLED 0.96" (I2C: SDA=GPIO 21, SCL=GPIO 22, VCC=3.3V) và chip nạp CH340 Micro-USB.
  - Nhận toàn bộ gói `CanPacket` RAW qua ESP-NOW (Channel 2), in log chi tiết (`CAN ID`, `DLC`, `HEX Data`, tần suất khung tin, theo dõi biến động byte) phục vụ phân tích/dò mã xe.
  - Thực hiện toàn bộ logic giải mã (OBD-II ISO 15765-4 / CAN ID Parser) và hiển thị thông số hoặc Live CAN Monitor lên màn hình OLED 0.96".

```
+-----------------------------------------+
|   Vehicle CAN Bus (CAN_H / CAN_L)       |
|   (250 kbps / 500 kbps, 11-bit / 29-bit)|
+-----------------------------------------+
                     | Differential CAN Signal
                     v
+-----------------------------------------+
|   SN65HVD230 CAN Transceiver (3.3V)     |
|   (VCC=3.3V, GND, Rs->GND/10k, 120Ω opt)|
+-----------------------------------------+
                     | TWAI / CAN (TX=GPIO 5, RX=GPIO 4)
                     v
+-------------------------------------------------------------+
| THIẾT BỊ 1 (GIAI ĐOẠN 1): ESP32-C3 SUPER MINI (CAN READER)  |
| • CPU Clock: 80MHz (Mát, tiết kiệm điện, chuẩn APB TWAI)     |
| • Module TWAI Hardware + Non-blocking Bus-Off Recovery      |
| • Đọc toàn bộ CAN Frame RAW (ID + Flags + DLC + 8 bytes)    |
| • Đóng gói CanPacket -> Phát Broadcast qua ESP-NOW (Ch. 2)  |
+-------------------------------------------------------------+
                     | ESP-NOW Wireless Broadcast (2.4GHz Channel 2)
                     | Gói tin: CanPacket (Magic 0xC5)
                     v
+-------------------------------------------------------------+
| THIẾT BỊ 2 (GIAI ĐOẠN 2): DASHBOARD DISPLAY NODE            |
| • Nhận gói tin RAW qua ESP-NOW (Queue-safe RX)              |
| • In Serial Monitor để phân tích CAN ID & Payload RAW       |
| • Giải mã thông số (RPM, Speed, ECT, TPS, Voltage, DTC...)  |
| • Hiển thị lên màn hình Dashboard & gửi lệnh ngược (nếu cần)|
+-------------------------------------------------------------+
```

---

## 2. ĐẶC TẢ GIAO THỨC TRUYỀN THÔNG RAW (`CanPacket`)

Gói tin trao đổi qua ESP-NOW cần nhỏ gọn, tối ưu độ trễ, đóng gói byte chuẩn `#pragma pack(push, 1)` (định nghĩa trong `can_protocol.h` của thư viện **EspHondaCanBus**):

```cpp
#pragma pack(push, 1)

static constexpr uint8_t CAN_PACKET_MAGIC = 0xC5;

enum class CanPacketType : uint8_t {
    HEARTBEAT_STATUS = 0x01,  // Nhịp tim & trạng thái TWAI/CAN Bus của Reader
    RAW_CAN_FRAME    = 0x02,  // Khung tin CAN thô nhận được từ Bus
    SEND_RAW_CAN     = 0x10,  // Lệnh từ Dashboard yêu cầu Reader phát khung CAN ra Bus
    CMD_ACK          = 0x11   // Phản hồi kết quả phát khung CAN từ Reader
};

enum class CanBusState : uint8_t {
    STOPPED    = 0,  // Chưa khởi động hoặc đã dừng
    RUNNING    = 1,  // Đang hoạt động (Listen-Only hoặc Normal)
    BUS_OFF    = 2,  // Lỗi Bus-Off (chờ tự phục hồi)
    RECOVERING = 3,  // Đang thực hiện chu trình phục hồi TWAI
    ERROR      = 4   // Lỗi khởi tạo phần cứng / driver
};

// Bit flags cho CanPacket.flags
static constexpr uint8_t CAN_FLAG_EXTD      = 0x01; // 1 = Extended ID (29-bit), 0 = Standard (11-bit)
static constexpr uint8_t CAN_FLAG_RTR       = 0x02; // 1 = Remote Transmission Request
static constexpr uint8_t CAN_FLAG_LISTEN    = 0x04; // 1 = Reader đang ở chế độ Listen-Only

struct CanPacket {
    uint8_t  magic;          // 0xC5 (CAN_PACKET_MAGIC)
    uint8_t  type;           // CanPacketType
    uint8_t  busState;       // CanBusState
    uint8_t  flags;          // Bitmask (EXTD, RTR, LISTEN_ONLY...)
    uint32_t canId;          // CAN Identifier (11-bit hoặc 29-bit)
    uint8_t  dlc;            // Chiều dài dữ liệu (0 - 8 bytes)
    uint8_t  data[8];        // Payload RAW của CAN frame
    uint32_t seq;            // Số thứ tự gói tin (phát hiện rớt gói ESP-NOW)
    uint32_t timestampMs;    // Timestamp (millis) tại thời điểm Reader xử lý
};

#pragma pack(pop)
```

> [!NOTE]
> - Kích thước `CanPacket` chỉ **25 bytes** (nằm rất gọn trong giới hạn 250 bytes/packet của ESP-NOW), đảm bảo độ trễ truyền cực thấp (< 2–3ms).
> - Khi `type == HEARTBEAT_STATUS`, trường `dlc` có thể bằng 0 hoặc mang thông tin thống kê bổ sung (ví dụ `seq` là tổng số frame đã đọc, `canId` là bitrate đang chạy hoặc mã lỗi).

---

## 3. YÊU CẦU CHI TIẾT CHO GIAI ĐOẠN 1: CAN READER (ESP32-C3 + SN65HVD230)

### 3.1. Module hóa & Tuân thủ kiến trúc (`AGENTS.md`)
Tách biệt hoàn toàn logic khỏi `main.cpp` thành các module độc lập (`.h` / `.cpp`) trong `src/` và `include/`:
1. **`include/pin_config.h`**: Khai báo tập trung toàn bộ chân GPIO (`PIN_CAN_TX`, `PIN_CAN_RX`, `PIN_LED_STATUS`, `PIN_BUTTON_BOOT`...).
2. **Thư viện `EspHondaCanBus` (`d:\projects\EspHondaCanBus` — `https://github.com/mvtcode/EspHondaCanBus`):**
   - `can_protocol.h`: Định nghĩa cấu trúc `CanPacket`, `CanPacketType`, `CanBusState`, `CanBitrate`, `CanMode`, `CanTelemetryData`.
   - `honda_can.h` & `honda_can.cpp`: Đóng gói ESP-IDF TWAI driver (`driver/twai.h`), hỗ trợ bitrate linh hoạt (`125 / 250 / 500 / 1000 kbps`, mặc định **500 kbps**), chế độ `LISTEN_ONLY` (mặc định an toàn) và `NORMAL`, RAII (`~HondaCan()` gọi `twai_driver_uninstall()`), non-blocking `update()`, theo dõi TWAI alerts và tự động phục hồi `BUS_OFF` không chặn (`twai_initiate_recovery()`).
   - `espnow_can_service.h` & `espnow_can_service.cpp`: Khởi tạo WiFi `WIFI_STA`, khóa **ESP-NOW Channel 2** (tránh nhiễu với nhánh K-Line ở Channel 1), Broadcast peer `FF:FF:FF:FF:FF:FF`, queue-safe RX callback để nhận `SEND_RAW_CAN` mà không block WiFi callback.
3. **Tiện ích Debug & Tương tác nhanh trên Reader (qua Serial & Nút BOOT GPIO 9):**
   - Bấm nút `PIN_BUTTON_BOOT` (có debounce non-blocking): chuyển đổi nhanh Bitrate (ví dụ 500 kbps $\leftrightarrow$ 250 kbps) hoặc ép khởi động lại TWAI driver khi test trên xe. (Lưu bitrate đang chọn vào NVS kèm dirty check nếu cần giữ cấu hình sau khi mất nguồn).
   - In log thống kê định kỳ (1 giây/lần qua `LOG_I` trong `include/log.h`): trạng thái bus (`RUNNING`/`BUS_OFF`), bitrate, số frame CAN RX/s, số gói ESP-NOW TX thành công/lỗi, và mẫu frame RAW mới nhất.

### 3.2. Lưu ý phần cứng SN65HVD230 với ESP32-C3 Super Mini
- **Nguồn cấp:** SN65HVD230 hoạt động ở **3.3V** (nối trực tiếp VCC vào chân `3V3` trên ESP32-C3 Super Mini, **không** cấp 5V).
- **Chân Rs (Pin 8 của SN65HVD230):** Nối GND (High-speed mode) hoặc qua điện trở 10kΩ xuống GND để giảm nhiễu sườn xung.
- **Điện trở đầu cuối 120Ω:**
  - Nếu câu song song (tap) vào mạng CAN Bus có sẵn trên xe (đã có sẵn điện trở 120Ω ở hai đầu bus): **không** gắn thêm trở 120Ω trên mạch đọc (hoặc tháo jumper 120Ω trên module SN65HVD230 nếu bus đã đủ trở kháng 60Ω).
  - Nếu test trên bàn với 2 node độc lập: phải đảm bảo có đủ điện trở 120Ω trên đường `CAN_H` – `CAN_L`.
- **Chân GPIO an toàn trên ESP32-C3 Super Mini:** Tránh các chân strapping (`GPIO 2`, `GPIO 8`, `GPIO 9`) và chân USB CDC (`GPIO 18`, `GPIO 19`) cho giao tiếp CAN. Khuyến nghị dùng `GPIO 4` (`PIN_CAN_RX`) và `GPIO 5` (`PIN_CAN_TX`).

---

## 4. YÊU CẦU CHI TIẾT CHO GIAI ĐOẠN 2: DASHBOARD DISPLAY (LÀM SAU)

Sau khi Node 1 (Reader) hoạt động ổn định và phát dữ liệu RAW chuẩn xác qua ESP-NOW:
1. **Cập nhật môi trường `can_dashboard_display` (IdeaSpark ESP32 + OLED 0.96" SSD1306 I2C):**
   - Dùng thư viện `EspHondaCanBus` nhận gói `CanPacket` (`CAN_PACKET_MAGIC = 0xC5`) trên **ESP-NOW Channel 2** (queue-safe qua `EspNowCanService::update()`).
   - Màn hình OLED 0.96" (`U8G2_SSD1306_128X64_NONAME_F_HW_I2C`, SDA=GPIO 21, SCL=GPIO 22, VCC=3.3V) hỗ trợ chuyển trang bằng nút BOOT (GPIO 0): **Live CAN Sniffer** (xem trạng thái Reader, Bitrate, FPS, số ID và các frame mới nhất) và **HUD Gauge** (RPM Bar, Speed, TPS, ECT, Voltage).
2. **Công cụ phân tích & Dò CAN ID (Serial CAN Sniffer / Monitor):**
   - Xuất dữ liệu RAW nhận được lên Serial Monitor theo định dạng chuẩn dễ đọc/lọc (`[Timestamp] ID=0x... [STD/EXT] DLC=8 DATA=XX XX ...`).
   - Hỗ trợ lệnh qua Serial để lọc theo CAN ID, theo dõi biến động byte (diff/watch), hoặc gửi thử khung `SEND_RAW_CAN` (ví dụ truy vấn OBD-II PIDs `0x7DF`).
3. **Bộ giải mã (CAN Decoder) & Giao diện Dashboard:**
   - Xây dựng module giải mã riêng biệt từ `CanPacket` sang `CanTelemetryData` (RPM, Tốc độ, TPS, Nhiệt độ nước, Điện áp, Cấp số...) tùy theo dòng xe mục tiêu.
   - Hiển thị trạng thái kết nối Reader (`HEARTBEAT_STATUS` / timeout mất tín hiệu) và thông số xe mượt mà trên OLED.

---

## 5. BẢNG PHÂN CÔNG CHÂN GPIO (CENTRALIZED PIN CONFIG)

Toàn bộ chân GPIO được quản lý tập trung tại `include/pin_config.h`:

| Thiết Bị | Tên Định Nghĩa | Chân GPIO | Mô Tả Kỹ Thuật |
| :--- | :--- | :--- | :--- |
| **ESP32-C3 Reader** | `PIN_CAN_RX` | **GPIO 4** | Nối tới chân `CRX` / `RXD` (Pin 4) của SN65HVD230 |
| **ESP32-C3 Reader** | `PIN_CAN_TX` | **GPIO 5** | Nối tới chân `CTX` / `TXD` (Pin 1) của SN65HVD230 |
| **ESP32-C3 Reader** | `PIN_LED_STATUS` | **GPIO 8** | LED xanh trên board ESP32-C3 (Active LOW, chớp khi TX ESP-NOW) |
| **ESP32-C3 Reader** | `PIN_BUTTON_BOOT` | **GPIO 9** | Nút BOOT vật lý trên ESP32-C3 (Nhấn giữ/bấm để đổi bitrate / reset bus) |
| **ESP32 WROOM Display** | `PIN_OLED_SDA` | **GPIO 21** | Chân I2C SDA nối màn hình OLED 0.96" SSD1306 *(VCC 3.3V)* |
| **ESP32 WROOM Display** | `PIN_OLED_SCL` | **GPIO 22** | Chân I2C SCL nối màn hình OLED 0.96" SSD1306 |
| **ESP32 WROOM Display** | `PIN_LED_STATUS` | **GPIO 2** | LED xanh trên board ESP32 (Active HIGH) |
| **ESP32 WROOM Display** | `PIN_BUTTON_BOOT` | **GPIO 0** | Nút BOOT vật lý trên ESP32 (Đổi trang hiển thị OLED) |

---

## 6. CẤU HÌNH PLATFORMIO & QUY CHUẨN THỰC THI

### 6.1. Định hướng cập nhật `platformio.ini` (khi triển khai code)
- Thay thế phụ thuộc `EspHondaKLine` bằng `EspHondaCanBus` (`symlink://d:/projects/EspHondaCanBus` khi dev local hoặc URL GitHub `https://github.com/mvtcode/EspHondaCanBus.git`).
- Đổi/bổ sung tên môi trường rõ ràng cho dự án CAN Bus:
  - `can_reader`: ESP32-C3 Super Mini (`esp32-c3-devkitm-1`), `COM9`, `board_build.f_cpu = 80000000L`, cờ `-DROLE_CAN_READER`, `-DESPNOW_CAN_CHANNEL=2`.
  - `can_dashboard_display`: IdeaSpark ESP32 + OLED 0.96" SSD1306 (`esp32dev`), `COM10`, cờ `-DROLE_DISPLAY_NODE`, `-DESPNOW_CAN_CHANNEL=2`.

### 6.2. Quy chuẩn an toàn PlatformIO CLI
> [!IMPORTANT]
> **Tuân thủ quy tắc PlatformIO CLI trong `AGENTS.md`:**
> - AI chỉ được phép chạy `pio run` để kiểm tra biên dịch.
> - **Tuyệt đối không** để AI tự ý chạy lệnh nạp firmware (`pio run -t upload`) hoặc mở Serial Monitor (`pio device monitor`).
> - Người dùng tự thực thi nạp code và xem log trên terminal cá nhân:

```bash
# Kiểm tra biên dịch cả 2 Node
pio run

# Nạp & theo dõi Node 1 (Reader - ESP32-C3 Super Mini trên COM9)
pio run -e can_reader -t upload
pio device monitor -e can_reader

# Nạp & theo dõi Node 2 (Dashboard - IdeaSpark ESP32 OLED 0.96" trên COM10)
pio run -e can_dashboard_display -t upload
pio device monitor -e can_dashboard_display
```
