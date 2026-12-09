# LPEnv — Nút đo môi trường điện năng thấp (ESP32-S3 + AHT20/BMP280)

> **Trạng thái:** v0.1 (bản khung do người thiết kế dự án duyệt). Mục `[CHƯA CHỐT]` ở §10 phải được cập nhật khi có quyết định.
> **Đối tượng đọc:** thành viên nhóm **và** coding agent (Copilot, Agy, Codex...). Agent đọc §9 trước khi sửa bất cứ thứ gì.

## 1. Mục tiêu và yêu cầu

Thiết bị nhúng điện năng thấp, chạy lâu dài, đo 3 thông số (nhiệt độ, độ ẩm, áp suất), xử lý/phân tích dữ liệu và truyền không dây (BLE, Wi-Fi). Tiêu chí tự đặt: **tiêu thụ điện ít nhất có thể**.

| Yêu cầu của giảng viên | Cách đáp ứng | Vị trí |
|---|---|---|
| Hiểu nguyên lý cảm biến, tín hiệu thu được | Tự viết phần chuyển đổi raw → đơn vị vật lý, giải thích hiệu chuẩn | `components/aht20`, `components/bmp280`, §5.1 |
| Xử lý, phân tích dữ liệu (không chỉ hiển thị) | Lọc median + EMA, đại lượng suy ra, phát hiện sự kiện, phiên đặc trưng hóa miền thời gian/tần số | `components/analysis`, `tools/analysis`, §5 |
| Truyền không dây | BLE advertising và Wi-Fi (MQTT), so sánh năng lượng | `components/communicate`, §6 |
| Đánh giá năng lượng (ngủ, hoạt động, Wi-Fi/BLE) | Đo và ước tính, ghi rõ phần nào đo, phần nào ước tính | §7 |

## 2. Phần cứng

| Thành phần | Chi tiết |
|---|---|
| MCU | ESP32-S3 N16R8 (16 MB flash, 8 MB PSRAM octal). **PSRAM tắt** trong `sdkconfig` vì không cần và tốn điện |
| Cảm biến | Module AHT20 + BMP280, chung bus I²C. AHT20 `0x38`; BMP280 `0x76` hoặc `0x77` |
| Nguồn | Pin Maxell CR2032 (~220 mAh ở dòng nhỏ) + tụ bulk 470 µF ESR thấp sát chân 3V3. USB khi demo/gỡ lỗi |
| Màn hình | QVGA SPI (model `[CHƯA CHỐT]`), **chỉ dùng ở chế độ DEMO** |

**Ràng buộc chân GPIO (bắt buộc tuân thủ):**
- Cấm dùng GPIO26–37 (flash và PSRAM octal). Tránh GPIO0, 3, 45, 46 (strapping) và GPIO19–20 (USB).
- Chân đánh thức deep sleep phải là GPIO0–21 (RTC).

| Tín hiệu | GPIO | Ghi chú |
|---|---|---|
| I2C_SDA / I2C_SCL | `[CHƯA CHỐT]` | pull-up có sẵn trên module cảm biến, kiểm tra không thừa |
| DISPLAY_DETECT | `[CHƯA CHỐT]` | pull-up nội; nối GND qua đầu cắm màn hình → mức thấp = có màn hình |
| SPI (SCK/MOSI/CS/DC/RST/BL) | `[CHƯA CHỐT]` | |
| SENSOR_PWR (tùy chọn) | `[CHƯA CHỐT]` | cấp nguồn cảm biến qua GPIO để cắt dòng rò khi ngủ |

**Lưu ý nguồn:** board dev có LDO, chip USB-UART, LED nguồn kéo dòng ngủ cao. Khi đo dòng ngủ có thể cấp thẳng vào chân 3V3 và tháo LED. **CR2032 không cấp nổi dòng đỉnh Wi-Fi** (hàng trăm mA), nên Wi-Fi chạy bằng USB/nguồn ngoài; pin chỉ dùng cho nhánh BLE.

## 3. Hai chế độ vận hành

Chọn chế độ ở mỗi lần boot/wake bằng cách đọc `DISPLAY_DETECT`. Một firmware, hai chế độ, truyền thông chọn qua `menuconfig`.

| | LOGGER (thu số liệu) | DEMO (trình bày trực tiếp) |
|---|---|---|
| Điều kiện | Không có màn hình | Có màn hình (USB) |
| Nhịp | Thức mỗi **10 phút** (cấu hình), sau đó deep sleep | Chạy liên tục, không ngủ; cập nhật màn hình **1 Hz**, gửi server **~20 s** |
| Việc làm | đo → xử lý → ghi bộ đệm → gửi (khi đến hạn) → ngủ | đo → xử lý → vẽ màn hình → gửi → hiển thị trạng thái gửi (RSSI, kết quả, độ trễ) |
| Nguồn | CR2032 (BLE) hoặc USB/nguồn ngoài (Wi-Fi) | USB |
| Mục đích | Thu dữ liệu báo cáo, đo năng lượng thực | Chứng minh hoạt động ổn định, đo đạc nhanh trước giảng viên |

Chế độ DEMO **không đại diện** cho tuổi thọ pin; số liệu năng lượng lấy từ LOGGER.

**Máy trạng thái LOGGER (một chu kỳ):**
`WAKE → đọc trạng thái RTC → khởi động đo song song AHT20 + BMP280 → đọc → hiệu chuẩn → lọc → đại lượng suy ra → kiểm tra sự kiện → thêm vào bộ đệm → (đến hạn hoặc có sự kiện?) bật radio gửi → lưu RTC → DEEP SLEEP`

## 4. Kiến trúc phần mềm (ESP-IDF, build bằng `idf.py`)

```
main/                  app_main, chọn chế độ, máy trạng thái (chỉ điều phối)
components/
  sensor_types/        header dùng chung (struct dữ liệu) — KHÔNG sửa tùy tiện
  i2c_bus/             bọc driver I2C master của ESP-IDF
  aht20/               driver AHT20 (khởi động đo, đọc, CRC)
  bmp280/              driver BMP280 (hiệu chuẩn, forced mode)
  temperature/         nhiệt độ đã hiệu chuẩn/lọc (có thể kết hợp 2 nguồn)
  humidity/            độ ẩm đã hiệu chuẩn/lọc
  pressure/            áp suất đã bù nhiệt/lọc
  analysis/            lọc, đại lượng suy ra, phát hiện sự kiện
  communicate/         ble_adv, wifi_mqtt, bộ đệm gửi
  power_mgr/           deep sleep, trạng thái RTC, đo thời gian thức
  display/             QVGA SPI (chỉ DEMO)
tools/
  server/              logger Python + trang dashboard tĩnh
  analysis/            script Python phân tích offline (FFT/PSD/Allan)
docs/                  số liệu đo, đồ thị, ảnh nối dây
```

**Quy ước giao diện:**
- Mỗi mô đun cung cấp `xxx_init()`, `xxx_start()`, `xxx_read()`, `xxx_deinit()`, trả `esp_err_t`. Tách `start` và `read` để hai cảm biến đo song song (AHT20 cần ≥ 80 ms).
- Các component **không gọi lẫn nhau**; chỉ `main` điều phối. Dữ liệu trao đổi qua struct trong `sensor_types.h`.
- Số thực dấu phẩy động hạn chế trên đường truyền; dùng số nguyên có hệ số (fixed-point).

```c
// components/sensor_types/include/sensor_types.h  (v0.1, có thể đổi khi nhóm đồng ý)
typedef struct {
    int16_t  temp_c_x100;   // 0.01 °C
    uint16_t rh_x100;       // 0.01 %RH
    uint32_t press_pa_x10;  // 0.1 Pa
    uint32_t t_rel_s;       // giây kể từ lúc khởi động hệ thống
    uint16_t seq;           // số thứ tự mẫu
    uint8_t  flags;         // bit0: sự kiện, bit1: mẫu lỗi, bit2: pin yếu
} env_sample_t;
```

## 5. Xử lý dữ liệu

### 5.1 Chuyển đổi tín hiệu thô (phải hiểu và giải thích được)
- **AHT20:** gửi `0xAC 0x33 0x00`, chờ ≥ 80 ms, đọc 7 byte (trạng thái + 20 bit RH + 20 bit T + CRC8, đa thức 0x31, khởi tạo 0xFF). `RH% = S_RH / 2^20 × 100`; `T°C = S_T / 2^20 × 200 − 50`. Kiểm tra bit hiệu chuẩn trong byte trạng thái khi khởi tạo; bit bận phải về 0 trước khi đọc.
- **BMP280:** đọc hệ số `dig_T1..T3`, `dig_P1..P9` (thanh ghi `0x88–0xA1`), đọc raw `0xF7–0xFC`, tính theo thuật toán bù số nguyên 32-bit trong datasheet Bosch. Nhiệt độ tính trước (`t_fine`), áp suất dùng `t_fine` để bù. Dùng **forced mode** (đo một lần rồi tự về sleep).
- Chọn oversampling và IIR dựa trên kết quả phiên đặc trưng hóa (§5.5), không chọn theo cảm tính.

### 5.2 Lọc nhiễu
Trung vị trên N mẫu ngắn (loại outlier) → EMA với hệ số `α` cấu hình. Trạng thái EMA và lịch sử áp suất lưu trong `RTC_DATA_ATTR` để giữ qua deep sleep.

### 5.3 Đại lượng suy ra
- **Điểm sương (Magnus):** `γ = ln(RH/100) + a·T/(b+T)`, `Td = b·γ / (a − γ)`, với `a = 17.62`, `b = 243.12 °C`.
- **Độ ẩm tuyệt đối (g/m³):** `AH = 6.112 · e^(17.67·T/(T+243.5)) · RH · 2.1674 / (273.15 + T)`.
- **Độ cao ước tính:** `h = 44330 · (1 − (p/p0)^(1/5.255))`, `p0` mặc định 1013.25 hPa (cấu hình).
- **Xu hướng áp suất 3 giờ:** hiệu áp suất hiện tại và 3 giờ trước, phân loại tăng/giảm nhanh/ổn định theo ngưỡng cấu hình.

### 5.4 Phát hiện sự kiện
Gửi sớm khi: áp suất giảm quá ngưỡng, nhiệt độ vọt, độ ẩm vọt, mẫu lỗi. Còn lại gộp N mẫu rồi gửi một lần để giảm số lần bật radio.

### 5.5 Phiên đặc trưng hóa (offline, bắt buộc cho báo cáo)
Cấp USB, lấy mẫu liên tục vài nghìn điểm, lưu CSV. Chạy `tools/analysis`: độ lệch chuẩn, **PSD/FFT**, **Allan deviation**. Kết quả dùng để giải thích vì sao chọn oversampling, IIR, `α`. (Dữ liệu ngủ-thức thưa không phân tích FFT được, nên cần phiên riêng này.)

## 6. Truyền thông và server

### 6.1 BLE (nhánh tiết kiệm điện)
Advertising không kết nối, không dùng GATT. Service data UUID `0x181A` (Environmental Sensing), bố cục tạm: `temp int16 | rh uint16 | press uint32 | seq uint16` (tổng ~10 byte, trong giới hạn 31 byte của quảng bá cũ). Đọc bằng nRF Connect trên điện thoại.

### 6.2 Wi-Fi + MQTT (nhánh có server)
```
ESP32 --MQTT--> Broker (đám mây) --+--> Dashboard (trang web tĩnh, MQTT qua WebSocket)
                                   +--> Logger Python trên laptop (ghi CSV/SQLite, chỉ chạy khi thu số liệu)
```
- Thiết bị là **client**: thức, kết nối, gửi, ngủ. **Không bao giờ** biến thiết bị pin thành server/AP.
- Topic: `lpenv/<device_id>/data` (bản tin có `retained`, để dashboard luôn thấy giá trị cuối kể cả khi laptop tắt), `lpenv/<device_id>/status`.
- Bản tin JSON (v0.1): `{"id":"node1","seq":123,"t":24.35,"rh":61.2,"p":1008.4,"dew":16.4,"ev":0,"rssi":-58,"vbat":2.95}`
- Laptop không chạy 24/7 nên thiết bị **phải đệm** mẫu chưa gửi trong RTC/NVS và gửi lại ở lần kết nối sau.
- Dùng mạng cùng LAN hoặc hotspot điện thoại khi demo (mạng trường có thể chặn thiết bị hoặc yêu cầu đăng nhập).
- **Bảo mật:** không commit SSID, mật khẩu, thông tin broker; để trong file `sdkconfig.defaults.local` (đã `.gitignore`). Dùng prefix topic riêng khó đoán.
- TLS tốn thêm thời gian kết nối và năng lượng. Ghi rõ cấu hình (có/không TLS) khi báo cáo năng lượng Wi-Fi.

## 7. Đánh giá năng lượng

**Công thức:** `I_tb = (I_ngủ·t_ngủ + Σ I_i·t_i) / T`; tuổi thọ ≈ `C_hiệu_dụng / I_tb` (với `C_hiệu_dụng` thấp hơn 220 mAh do dòng xung và điện áp cắt). Chia chu kỳ thành pha: boot, đo, xử lý, radio, tắt.

**Dụng cụ hiện có:** đồng hồ vạn năng Aneng M118A (thang dòng thấp nhất 20 mA, không có µA), tụ 470 µF, điện trở thấp nhất 10 Ω.
- **Dòng ngủ (µA):** phương pháp xả tụ. Cấp board từ tụ 470 µF (đã nạp), đo điện áp tụ theo thời gian bằng chế độ đo áp: `I = C·ΔV/Δt`. Hiệu chuẩn bằng một tải điện trở đã biết (ví dụ ~100 kΩ), vì tụ có sai số và dòng rò.
- **Dòng thức/đỉnh/Wi-Fi:** đồng hồ **không** đo được. Dùng module INA219/INA226 hoặc mượn oscilloscope/PPK2. **Không mắc đồng hồ nối tiếp khi chạy Wi-Fi** (vượt 20 mA có thể nổ cầu chì hoặc sập nguồn).
- Mọi số liệu ghi rõ **[ĐO]** hay **[ƯỚC TÍNH từ datasheet]** trong `docs/power.md`.

**Bảng cần điền (`docs/power.md`):** dòng ngủ; dòng và thời gian từng pha thức; năng lượng mỗi chu kỳ (BLE, Wi-Fi không TLS, Wi-Fi có TLS); tuổi thọ ước tính theo chu kỳ 10 phút.

**Danh sách tối ưu:** CPU 80 MHz; tắt PSRAM; giảm log; rút ngắn boot; đo hai cảm biến song song; BLE advertising thay vì kết nối; Wi-Fi: IP tĩnh, lưu BSSID/kênh, hạ công suất TX, gửi gộp, tránh TLS khi đo; cắt nguồn cảm biến qua GPIO nếu cần.

## 8. Quy trình làm việc

| Phụ trách | Mô đun |
|---|---|
| Thiết kế dự án / phần cứng | `main`, `power_mgr`, `sensor_types`, đo năng lượng, README, tích hợp |
| Thành viên A | `aht20`, `temperature`, `humidity`; sau đó `tools/server` (dashboard) |
| Thành viên B | `bmp280`, `pressure`, hiệu chuẩn |
| Thành viên C | `analysis`, `tools/analysis` |
| Thành viên D | `communicate` (BLE trước, Wi-Fi/MQTT sau) |

*(phân công đề xuất, điều chỉnh tại §10)*

- **Git:** mỗi mô đun một nhánh `feature/<tên>`; chỉ người thiết kế merge vào `main`. Commit nhỏ, thông điệp rõ.
- **Giao diện trước:** `sensor_types.h` và bộ sinh dữ liệu giả được chốt ngày 1–2 để `analysis` và `communicate` làm song song khi chưa có phần cứng.
- **Định nghĩa xong (DoD) cho một mô đun:** build sạch, có test đơn lẻ trên phần cứng (hoặc dữ liệu giả), có mô tả ngắn trong `components/<tên>/README.md`, không vi phạm §9.
- **Lệnh cơ bản:** `idf.py set-target esp32s3`, `idf.py menuconfig`, `idf.py build`, `idf.py -p <cổng> flash monitor`.

**Lịch 14 ngày:**

| Ngày | Mốc |
|---|---|
| 1–2 | Chốt giao diện, tạo repo/khung ESP-IDF, đo baseline dòng ngủ board trần |
| 3–5 | Driver và mô đun, test đơn lẻ |
| 6–8 | Tích hợp `main`, BLE chạy với nRF Connect |
| 9–10 | Wi-Fi/MQTT + dashboard, phân tích, phiên đặc trưng hóa |
| 11–12 | Đo năng lượng đầy đủ, tối ưu, thử pin + tụ |
| 13–14 | Báo cáo, so sánh BLE/Wi-Fi, tập demo, dự phòng |

## 9. Hướng dẫn cho coding agent

1. **Đọc README này trước khi sửa.** Chỉ làm trong phạm vi mô đun được giao (§8).
2. **Không đổi** `sensor_types.h`, tên topic, định dạng JSON/BLE payload, bảng chân GPIO nếu chưa có người thiết kế đồng ý; nếu cần đổi, đề xuất thay đổi kèm lý do.
3. **Ưu tiên năng lượng:** không dùng chờ bận (busy-wait) hoặc `vTaskDelay` dài khi đang thức; không in log dài ở LOGGER; luôn giải phóng/tắt ngoại vi trước khi ngủ.
4. **Không dùng GPIO cấm** (§2). Không bật PSRAM.
5. **Không hard-code** thông tin Wi-Fi/broker; dùng `menuconfig` và file cục bộ.
6. Mọi hằng số có ý nghĩa vật lý (hệ số, ngưỡng) đặt trong Kconfig hoặc header cấu hình, có chú thích đơn vị.
7. Phần chuyển đổi cảm biến phải **kèm chú thích giải thích công thức** (phục vụ yêu cầu "hiểu nguyên lý").
8. Khi không chắc về thông số phần cứng, ghi `TODO(hardware)` thay vì đoán.

## 10. [CHƯA CHỐT]

- Model màn hình QVGA SPI và driver (ILI9341? ST7789?), chân SPI/I²C/DISPLAY_DETECT.
- Broker: dịch vụ đám mây nào (kiểm tra điều kiện miễn phí hiện hành) hay tự chạy Mosquitto trên laptop + tunnel.
- Cách hiển thị dashboard (trang tĩnh trên GitHub Pages hay phục vụ từ laptop).
- Dụng cụ đo dòng thức/đỉnh: INA219/INA226 hay mượn oscilloscope/PPK2.
- Phân công cuối cùng cho thành viên A–D.
- Tên chính thức của dự án và `device_id`.
