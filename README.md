# ESP32 Honda CAN Bus & Secured ESP-NOW Wireless Telemetry

Hệ thống đọc/giải mã **CAN Bus** thời gian thực (chuẩn CAN 2.0A 11-bit & CAN 2.0B 29-bit, hỗ trợ **OBD-II** và **Honda Euro 5 UDS DID `0x0110`**) sử dụng **ESP32-C3 Super Mini + SN65HVD230**, truyền dữ liệu không dây qua **ESP-NOW Channel 2** được bảo mật 3 lớp tới các màn hình Dashboard (**ESP32 OLED 0.96"** và **ESP32-S3 3.5" Touch 480×320**).

> [!NOTE]
> **Trạng thái kiểm thử thực tế:** Source code đã được test thực tế chạy OK và ổn định trên xe **Honda SH350i**. Các dòng xe Honda Euro 5 / OBD-II khác có thể có chút khác biệt về CAN ID, DID hoặc byte giải mã (nếu có).

---

## 1. Kiến Trúc Hệ Thống & 4 Môi Trường Build

Dự án được cấu trúc module hóa cho 4 thiết bị/vai trò trong [`platformio.ini`](platformio.ini), dùng chung thư viện lõi [`EspHondaCanBus`](https://github.com/Smart-Iot-Vn/EspHondaCanBus) và một file cấu hình khóa bảo mật `.env` duy nhất:

| Environment                 | Phần cứng mục tiêu                                    | Vai trò chính                                                                                                                                                                                                                            |
| :-------------------------- | :---------------------------------------------------- | :--------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| **`can_reader`**            | ESP32-C3 Super Mini + SN65HVD230 (CPU 80MHz)          | **Node 1 (Gateway trên xe):** Đọc TWAI CAN Bus (125/250/500/1000 kbps), tự phục hồi `BUS_OFF` không chặn, Auto-Probe OBD-II / UDS DID `0x0110`, bắc cầu 2 chiều (`SEND_RAW_CAN` có kiểm soát bảo mật) qua ESP-NOW Ch2.                   |
| **`can_reader_sim`**        | ESP32-C3 Super Mini (CPU 80MHz)                       | **Node mô phỏng trên bàn:** Giả lập ECU Honda SH350i (UDS DID `0x0110` ISO-TP 56B) & OBD-II 11/29-bit phát qua ESP-NOW Ch2, hỗ trợ Eco mode và Web Serial UI ([`tools/can_simulator_ui/index.html`](tools/can_simulator_ui/index.html)). |
| **`can_dashboard_display`** | IdeaSpark ESP32 + OLED 0.96" SSD1306 (I2C)            | **Node 2 (Dashboard gọn nhẹ):** Nhận gói RAW qua ESP-NOW Ch2, giải mã telemetry, 4 trang hiển thị OLED (`HUD_MAIN`, `SENSORS`, `PEAK_TRIP`, `LIVE_CAN`) + Serial CAN Sniffer.                                                            |
| **`can_dashboard_s3`**      | ESP32-S3 3.5" 480×320 Touch (`JC3248W535`) + GPS + SD | **Node 3 (Dashboard màu cảm ứng):** 4 chế độ HUD, Bản đồ số từ thẻ SD (có WiFi Sync tải map), đọc/xóa DTC, Freeze Frame Mode `0x02`, Debug RAW IN/OUT.                                                                                   |

```text
Vehicle CAN Bus (CAN_H / CAN_L, 500 kbps)
        │
        ▼
SN65HVD230 (3.3V) ── TWAI (RX=GPIO4, TX=GPIO5) ──► ESP32-C3 CAN Reader (80MHz)
                                                          │
   ESP-NOW Channel 2 (Unicast AES-128 CCMP + HMAC-SHA256 + Anti-Replay)
        ├─────────────────────────────────────────────────┴──────────────────────┐
        ▼                                                                        ▼
ESP32 + OLED 0.96" (Node 2)                                          ESP32-S3 3.5" Touch (Node 3)
```

---

## 2. Bảo Mật ESP-NOW 3 Lớp & Cấu Hình `.env` Dùng Chung

Mặc định ESP-NOW Broadcast không hỗ trợ mã hóa CCMP và ai trong vùng phủ sóng cũng có thể nghe lén hoặc gửi gói `SEND_RAW_CAN` giả mạo lên CAN Bus xe. Dự án đã triển khai kiến trúc bảo mật 3 lớp qua [`EspNowSecurityHelper`](src/security/espnow_security_helper.h) và [`EspNowCanService`](https://github.com/Smart-Iot-Vn/EspHondaCanBus):

1. **Tầng truyền tải (Transport Security — AES-128 CCMP):**
   - Tắt hoàn toàn Broadcast `FF:FF:FF:FF:FF:FF` khi bật `ESPNOW_SECURITY_STRICT=1`.
   - Cấu hình `PMK` (Primary Master Key 16 bytes) và `LMK` (Local Master Key 16 bytes) trên từng peer Unicast (hỗ trợ tối đa 6 trusted peers — đủ cho cả Reader, Simulator, OLED và S3 chạy song song).
2. **Tầng xác thực thiết bị (Device Authentication):**
   - Chỉ nhận gói tin từ danh sách địa chỉ MAC tin cậy (`MAC_*` trong `.env` hợp nhất với peer đã ghép nối trong NVS).
   - Mọi gói tin được đóng gói trong `SecureCanEnvelope` (45 bytes, magic `0xC6`) kèm chữ ký **HMAC-SHA256** (8 bytes cắt gọn qua `mbedtls`, khóa `ESPNOW_HMAC_KEY`).
3. **Tầng ứng dụng (Anti-Replay & Chống Remote CAN Injection):**
   - Mỗi node tăng `bootEpoch` (`uint32_t`) trong NVS **đúng 1 lần khi khởi động** (hoặc khi S3 bật lại ESP-NOW sau khi tắt WiFi Sync) kết hợp bộ đếm `wireSeq` trong RAM — bảo vệ tuổi thọ Flash NVS theo chuẩn `AGENTS.md`.
   - Kiểm tra chống phát lại (sliding window 32-bit cho stream CAN, tăng đơn điệu tuyệt đối cho lệnh điều khiển `SEND_RAW_CAN`).
   - Hỗ trợ chính sách `ESPNOW_ALLOW_CLEAR_DTC=0/1` để cho phép hoặc chặn lệnh xóa lỗi (OBD Mode `0x04` / UDS `0x14`) từ xa.

### Cách cấu hình file `.env` (dùng chung cho cả 4 environment)

1. **Cách nhanh nhất (tạo `.env` và sinh sẵn 3 key ngẫu nhiên bằng tool tích hợp):**
   ```bash
   python tools/gen_env.py
   ```
   \_(Hoặc `python tools/gen_env.py --print` để in key mẫu, `python tools/gen_env.py --rotate` để xoay key mới mà vẫn giữ nguyên các `MAC\__`đang có trong`.env`.)\*
2. **Hoặc copy thủ công từ `.env.example` sang `.env` và tự sinh key 16-byte (32 ký tự hex):**
   - **OpenSSL** _(Git Bash / Linux / macOS — chạy 3 lần cho `ESPNOW_PMK`, `ESPNOW_LMK`, `ESPNOW_HMAC_KEY`)_:
     ```bash
     openssl rand -hex 16
     ```
   - **Python 3**:
     ```bash
     python -c "import secrets; print(secrets.token_hex(16).upper())"
     ```
   - **Windows PowerShell**:
     ```powershell
     $b=New-Object byte[] 16; [Security.Cryptography.RandomNumberGenerator]::Create().GetBytes($b); ($b|%{$_.ToString('X2')})-join''
     ```
3. Cấu trúc file `.env` (đã được thêm vào [`.gitignore`](.gitignore), **tuyệt đối không commit lên Git**):

   ```ini
   ESPNOW_SECURITY_STRICT=1
   ESPNOW_ALLOW_CLEAR_DTC=1

   ESPNOW_PMK=<32_KY_TU_HEX_NGUON_CHINH>
   ESPNOW_LMK=<32_KY_TU_HEX_MA_HOA_CCMP>
   ESPNOW_HMAC_KEY=<32_KY_TU_HEX_XAC_THUC_HMAC>

   # Tùy chọn tách LMK riêng từng board (để trống nếu dùng chung ESPNOW_LMK)
   ESPNOW_LMK_CAN_READER=
   ESPNOW_LMK_CAN_SIM=
   ESPNOW_LMK_OLED=
   ESPNOW_LMK_S3=

   # Địa chỉ STA MAC của từng board (lấy qua Serial Monitor lệnh `mac`)
   MAC_CAN_READER=00:00:00:00:00:00
   MAC_CAN_SIM=00:00:00:00:00:00
   MAC_DASHBOARD_OLED=00:00:00:00:00:00
   MAC_DASHBOARD_S3=00:00:00:00:00:00
   ```

4. Khi chạy `pio run`, script [`tools/load_env.py`](tools/load_env.py) tự động đọc `.env`, kiểm tra hợp lệ và sinh header tạm trong `.pio/build/<env>/generated/env_secrets.h` cho toàn bộ 4 environment dùng chung một bộ key.

### Quy trình ghép nối MAC lần đầu (2 cách)

- **Cách 1 (Khuyên dùng — cố định trong `.env`):** Nạp firmware lần đầu cho từng board $\rightarrow$ mở Serial Monitor xem dòng `Local STA MAC: XX:XX:XX:XX:XX:XX` (hoặc gõ `mac`) $\rightarrow$ điền MAC các board vào `.env` $\rightarrow$ nạp lại firmware.
- **Cách 2 (Ghép nối động qua Serial + lưu NVS):** Gõ `peer add <AA:BB:CC:DD:EE:FF>` trên Serial Monitor của cả 2 đầu (ví dụ trên Reader thêm MAC của S3, trên S3 thêm MAC của Reader). Dùng `secstat` hoặc `peer list` để kiểm tra trạng thái phiên và bộ đếm `Untrusted` / `AuthFail` / `Replay`.

---

## 3. Phân Công Chân GPIO Tập Trung (`include/pin_config.h`)

| Thiết bị                    | Macro                          |          GPIO           | Chức năng                                                                                |
| :-------------------------- | :----------------------------- | :---------------------: | :--------------------------------------------------------------------------------------- |
| **ESP32-C3 Reader**         | `PIN_CAN_RX`                   |          **4**          | Nối chân `CRX / RXD` (Pin 4) của SN65HVD230                                              |
| **ESP32-C3 Reader**         | `PIN_CAN_TX`                   |          **5**          | Nối chân `CTX / TXD` (Pin 1) của SN65HVD230                                              |
| **ESP32-C3 Reader / Sim**   | `PIN_LED_STATUS`               |          **8**          | LED trạng thái onboard (Active LOW)                                                      |
| **ESP32-C3 Reader / Sim**   | `PIN_BUTTON_BOOT`              |          **9**          | Nút BOOT (Reader: đổi bitrate / long-press đổi `LISTEN`/`NORMAL`; Sim: đổi preset / Eco) |
| **ESP32 OLED 0.96"**        | `PIN_OLED_SDA` / `SCL`         |       **21 / 22**       | Giao tiếp I2C màn hình SSD1306 _(VCC 3.3V)_                                              |
| **ESP32 OLED 0.96"**        | `PIN_LED_STATUS` / `BOOT`      |        **2 / 0**        | LED onboard (Active HIGH) / Nút BOOT chuyển trang                                        |
| **ESP32-S3 (`JC3248W535`)** | QSPI LCD `CS/SCK/D0..D3/BL`    | **45/47/21/48/40/39/1** | Màn hình 3.5" 480×320 + Đèn nền PWM                                                      |
| **ESP32-S3 (`JC3248W535`)** | Touch I2C `SDA/SCL/INT`        |      **4 / 8 / 3**      | Cảm ứng điện dung                                                                        |
| **ESP32-S3 (`JC3248W535`)** | MicroSD SPI `CS/MOSI/SCK/MISO` |  **10 / 11 / 12 / 13**  | Thẻ nhớ lưu bản đồ số                                                                    |
| **ESP32-S3 (`JC3248W535`)** | GPS UART `RX / TX`             |       **44 / 43**       | Jack P1 cạnh USB-C (`9600 bps`)                                                          |

> [!IMPORTANT]
> **Lưu ý phần cứng SN65HVD230:** Cấp nguồn **3.3V** (không cấp 5V). Nếu đấu song song vào mạng CAN có sẵn trên xe (đã có điện trở đầu cuối 60Ω tương đương), không gắn thêm trở 120Ω; nếu test 2 node trên bàn thì đảm bảo bus có điện trở đầu cuối 120Ω.

---

## 4. Biên Dịch, Nạp Firmware & Lệnh Serial

### Lệnh PlatformIO CLI

```bash
# Biên dịch kiểm tra toàn bộ 4 môi trường
pio run

# Nạp & theo dõi Node 1 (CAN Reader - COM9)
pio run -e can_reader -t upload
pio device monitor -e can_reader

# Nạp & theo dõi Node Simulator
pio run -e can_reader_sim -t upload
pio device monitor -e can_reader_sim

# Nạp & theo dõi Node 2 (ESP32 OLED 0.96" - COM10)
pio run -e can_dashboard_display -t upload
pio device monitor -e can_dashboard_display

# Nạp & theo dõi Node 3 (ESP32-S3 3.5" Touch)
pio run -e can_dashboard_s3 -t upload
pio device monitor -e can_dashboard_s3
```

### Lệnh Serial Debug phổ biến

- **Bảo mật & Peer (có trên cả 4 node):** `mac` | `secstat` | `peer list` | `peer add <MAC> [32_hex_lmk]` | `peer del <MAC>` | `peer clear`
- **CAN Reader (`can_reader`):** `help` | `stat` | `rate <125|250|500|1000>` | `mode <listen|normal>` | `autoprobe <on|off>` | `rawlog <on|off>` | `d110 <on|off>` | `uds <did>` | `udsscan [start end]` | `tx <id> [b...]`
- **Simulator (`can_reader_sim`):** `help` | `stat` | `eco on|off` | `tx on|off` | `stream <uds|obd29|obd11>` | `#PRESET <stop|idle|cruise|accel|fault>`
- **S3 Dashboard (`can_dashboard_s3`):** `help` | `stat` | `mode 1..4` | `sync` | `wifi <ssid> <pw>` | `gps` | `dtc` | `clear_dtc` | `freeze`

---

## 5. Bộ Công Cụ Hỗ Trợ (`tools/`)

| Công cụ                 | Đường dẫn                                                                | Chức năng                                                                                                                                                                                  |
| :---------------------- | :----------------------------------------------------------------------- | :----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| **Key Generator**       | [`tools/gen_env.py`](tools/gen_env.py)                                   | Tạo file `.env` và sinh khóa ngẫu nhiên 128-bit (`--print`, `--rotate`, `--force`, `--per-node`).                                                                                          |
| **Build Env Loader**    | [`tools/load_env.py`](tools/load_env.py)                                 | Script PlatformIO (`extra_scripts`) tự đọc `.env` và sinh `env_secrets.h` cho cả 4 env khi chạy `pio run`.                                                                                 |
| **Web Simulator UI**    | [`tools/can_simulator_ui/index.html`](tools/can_simulator_ui/index.html) | Giao diện Web Serial (Chrome/Edge) điều khiển node `can_reader_sim`: đồng hồ ảo, giả lập âm thanh động cơ, preset chạy thử.                                                                |
| **Serial Logger**       | [`tools/serial-logger/index.js`](tools/serial-logger/index.js)           | Theo dõi cổng COM kèm timestamp, giữ `DTR=0, RTS=0` không reset ESP32-C3, tự reconnect và lưu file vào `log/`.                                                                             |
| **Map Tile Downloader** | [`tools/download_map_tiles.py`](tools/download_map_tiles.py)             | Tải sẵn bản đồ số (`groad`, `gsat`, `carto`, `osm`) về `/map_cache_v2` để chép vào thẻ MicroSD cho `can_dashboard_s3`.                                                                     |
| **Firmware Merger**     | [`tools/merge_firmware.py`](tools/merge_firmware.py)                     | Gộp `bootloader.bin`, `partitions.bin`, [`tools/boot_app0.bin`](tools/boot_app0.bin) và `firmware.bin` thành `merged_firmware_0x00.bin` (chi tiết tại [`FLASH_GUIDE.md`](FLASH_GUIDE.md)). |

### 5.1. Giao Diện Web Simulator (`tools/can_simulator_ui`)

1. Nạp firmware `can_reader_sim` lên ESP32-C3 Super Mini.
2. Mở trực tiếp [`tools/can_simulator_ui/index.html`](tools/can_simulator_ui/index.html) bằng **Google Chrome** hoặc **Microsoft Edge** (hỗ trợ Web Serial API).
3. Chọn baudrate `115200 bps` $\rightarrow$ bấm **Kết nối Serial** $\rightarrow$ chọn cổng COM của `can_reader_sim` để điều khiển RPM, tốc độ, TPS, lỗi MIL/ABS và phát gói qua ESP-NOW Ch2 theo thời gian thực.

### 5.2. Ghi Log Cổng COM Tự Động (`tools/serial-logger`)

```bash
# 1. Cài dependencies (chỉ cần chạy 1 lần)
cd tools/serial-logger
npm install

# 2. Chạy nhanh theo script có sẵn
npm run reader       # Ghi log COM9 (CAN Reader)
npm run dashboard    # Ghi log COM10 (OLED Dashboard)
npm start            # Mặc định COM9 @ 115200 bps

# 3. Hoặc chạy trực tiếp từ thư mục gốc với tùy chọn cổng/file
node tools/serial-logger/index.js --list                    # Liệt kê các cổng COM
node tools/serial-logger/index.js COM9                      # Chọn cổng nhanh (mặc định 115200)
node tools/serial-logger/index.js --port COM10 --baud 115200
node tools/serial-logger/index.js -p COM9 -o log/custom.log # Chỉ định file xuất log
node tools/serial-logger/index.js -p COM9 --no-reconnect    # Tắt tự động kết nối lại
```

### 5.3. Tải Trước Bản Đồ Offline Cho S3 (`tools/download_map_tiles.py`)

Tải mảnh bản đồ Slippy Map trên máy tính theo đúng cấu trúc `/map_cache_v2/{prov}/{z}/{x}_{y}.{ext}` rồi copy thư mục `map_cache_v2` vào thư mục gốc thẻ nhớ MicroSD của `can_dashboard_s3`:

```bash
# Tải theo thành phố có sẵn (hanoi, hcm, danang, haiphong, cantho, nhatrang, dalat, hue, halong, vungtau, quynhon, bmt, sapa, phuquoc)
python tools/download_map_tiles.py --city hanoi --zooms 11 12 13 14 15 --provider groad --out E:\map_cache_v2

# Hoặc tải theo tọa độ tùy chọn với đầy đủ các provider (groad, gsat, carto, osm)
python tools/download_map_tiles.py --lat 10.7769 --lon 106.7009 --radius-km 8 --zooms 12 13 14 15 --provider all --out E:\map_cache_v2
```

### 5.4. Gộp Firmware Thành File Duy Nhất (`tools/merge_firmware.py`)

Xem hướng dẫn đầy đủ tại [`FLASH_GUIDE.md`](FLASH_GUIDE.md) để tạo file `merged_firmware_0x00.bin` (nạp từ địa chỉ `0x00` bằng ESP Flash Download Tool, `esptool.py` hoặc Web Flasher).

---

## 👨‍💻 Tác Giả & Bản Quyền

- **Tác giả:** **[Mạc Tân](https://www.facebook.com/mvt.hp.star/)** (`mvtcode`)
- **GitHub:** [https://github.com/mvtcode](https://github.com/mvtcode) · [Smart-Iot-Vn/esp32-honda-can-bus](https://github.com/Smart-Iot-Vn/esp32-honda-can-bus)
- **Hotline / Zalo:** [0964 335 688](tel:0964335688)
- **Mã nguồn:** Mã nguồn mở phục vụ nghiên cứu, học tập và ứng dụng thực tế trên các dòng vi điều khiển ESP32 / ESP8266 / Arduino.

⭐ _Nếu thấy dự án hữu ích, hãy tặng 1 Star trên GitHub để ủng hộ tác giả nhé!_
