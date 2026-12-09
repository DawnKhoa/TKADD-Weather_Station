Đây là gì?

- Đây là dự án nhúng của nhóm TKADD làm về thu dữ liệu thời tiết.  
- Dự án sẽ thu thập 3 loại dữ liệu là Nhiệt độ, Độ ẩm và Áp suất; dự án sử dụng vi điều khiển là Freenove ESP32-S3 và module ngoại vi kép AHT20 \+ BMP280.

Sơ đồ phân bổ GPIO:

| Tên tín hiệu | Chân cắm GPIO |
| :---: | :---: |
| SDA | 14 |
| SCL | 13 |
| LCD\_CS | 8 |
| LCD\_DC | 18 |
| LCD\_RST | 17 |
| LCD\_MOSI | 16 |
| LCD\_CLK | 15 |

---

## Kế hoạch - Plan

### 1. Thông số & Quyết định kiến trúc đã chốt (v1.0 → v2.0)

- **Tên dự án:** **TKADD** (`device_id` mặc định: `tkadd-node1`).
- **Phần cứng:** Freenove ESP32-S3 (N16R8, tắt PSRAM trong `sdkconfig`), module kép **AHT20 + BMP280** (`SDA = GPIO14`, `SCL = GPIO13`, nguồn `3.3V` trực tiếp), màn hình **ST7789VW** (`CS = 8`, `DC = 18`, `RST = 17`, `MOSI = 16`, `CLK = 15`, đèn nền nối `3.3V`).
- **Môi trường phát triển:** **ESP-IDF v6.0.2** tại `~/esp32_projects/esp-idf/export.sh` (kích hoạt qua alias `runenv`).
- **Chiến lược triển khai:**
  - **v1.0 ("Chạy được trước, tối ưu sau"):** Cắm cáp USB liên tục để kiểm thử từng bước trên **Serial Monitor**. Ưu tiên **Hướng A**: Cảm biến → Xử lý/Phân tích → **Wi-Fi WebServer nhúng trên ESP32** → **BLE Advertising + Deep Sleep** → **LCD ST7789VW** (tham khảo `~/Projects/ESP32-CAM/DanysnXD/components/display/st7789.{c,h}`, bỏ phần `pcf8575`) → **Phân tích offline (FFT/PSD/Allan) & Đánh giá năng lượng**.
  - **v2.0 (Tối ưu & mở rộng):** Sau khi v1.0 ổn định, chuyển sang **MQTT Client + Broker cloud** (nếu cần), bổ sung `DISPLAY_DETECT` / `SENSOR_PWR` và tối ưu triệt để để chạy **pin Li-Po 3.7V** lâu dài.

---

### 2. Kế hoạch triển khai chi tiết theo giai đoạn

#### Giai đoạn 0: Khởi tạo Git, Môi trường & Khung dự án ESP-IDF
1. **Khởi tạo Git & bảo mật cấu hình:**
   - Khởi tạo kho Git tại `/home/danysn/Projects/EMSY`, tạo `.gitignore` (loại trừ `build/`, `sdkconfig`, `sdkconfig.defaults.local`, file log/CSV tạm).
2. **Tạo cấu trúc thư mục chuẩn (theo `README.md` §4):**
   - `main/`, `components/{sensor_types,i2c_bus,aht20,bmp280,temperature,humidity,pressure,analysis,communicate,power_mgr,display}/`, `tools/analysis/`, `docs/`.
3. **Cấu hình `sdkconfig.defaults` & Kconfig:**
   - Target `esp32s3`, tắt PSRAM (`CONFIG_SPIRAM=n`), cấu hình log mức hợp lý, tạo `Kconfig.projbuild` cho các tham số: chu kỳ đo, ngưỡng sự kiện, hệ số EMA `α`, chế độ vận hành (`DEMO_WEBSERVER` / `LOGGER_BLE_SLEEP`), thông tin Wi-Fi cục bộ (`sdkconfig.defaults.local`).
4. **Chốt giao diện dữ liệu dùng chung:**
   - Tạo `components/sensor_types/include/sensor_types.h` định nghĩa `env_sample_t` (dùng số nguyên fixed-point: `temp_c_x100`, `rh_x100`, `press_pa_x10`, `t_rel_s`, `seq`, `flags`).
- **Kiểm thử (Monitor):** Chạy `runenv`, `idf.py set-target esp32s3`, `idf.py build` sạch lỗi; nạp lên board và kiểm tra Monitor in thông tin khởi động, xác nhận PSRAM đã tắt.

#### Giai đoạn 1: Bus I²C & Driver cảm biến (`i2c_bus`, `aht20`, `bmp280`, `temperature`, `humidity`, `pressure`)
1. **`components/i2c_bus`:**
   - Bọc driver `driver/i2c_master.h` của ESP-IDF v6.0.2 trên `SDA=14`, `SCL=13`.
   - Viết hàm `i2c_bus_scan()` để tự động dò thiết bị trên bus (do chưa biết BMP280 dùng `0x76` hay `0x77`).
2. **`components/aht20`:**
   - Hiện thực `aht20_init()`, `aht20_start()`, `aht20_read()`, `aht20_deinit()`.
   - Kiểm tra bit hiệu chuẩn khi init, gửi lệnh đo `0xAC 0x33 0x00`, tách pha `start`/`read` để không chờ bận (đảm bảo ≥ 80 ms), kiểm tra **CRC8** (đa thức `0x31`, init `0xFF`), chuyển đổi 20-bit RH & T kèm chú thích công thức vật lý.
3. **`components/bmp280`:**
   - Tự dò địa chỉ `0x76` / `0x77`, kiểm tra Chip ID (`0x58`), đọc hệ số hiệu chuẩn `dig_T1..T3`, `dig_P1..P9` (`0x88–0xA1`).
   - Cấu hình **forced mode**, hiện thực thuật toán bù số nguyên 32-bit theo datasheet Bosch (`t_fine` trước, áp suất sau) kèm chú thích giải thích công thức.
4. **`temperature`, `humidity`, `pressure`:**
   - Chuẩn hóa đầu ra về fixed-point của `env_sample_t` (có thể kết hợp/đối chiếu nhiệt độ giữa AHT20 và BMP280).
- **Kiểm thử (Monitor):** Monitor in danh sách địa chỉ I²C quét được (`0x38` và `0x76`/`0x77`), đọc song song 2 cảm biến mỗi 1–2s, hiển thị giá trị raw, trạng thái CRC OK, nhiệt độ (°C), độ ẩm (%RH) và áp suất (hPa) hợp lý.

#### Giai đoạn 2: Xử lý tín hiệu, Đại lượng suy ra & Phát hiện sự kiện (`analysis`)
1. **Lọc nhiễu (`Median + EMA`):**
   - Lọc trung vị (Median) trên cửa sổ N mẫu ngắn để loại bỏ điểm nhiễu đột biến (outlier), sau đó đưa qua bộ lọc **EMA** với hệ số `α` cấu hình qua Kconfig.
   - Lưu trạng thái EMA và lịch sử áp suất vào `RTC_DATA_ATTR` để bảo toàn qua deep sleep.
2. **Đại lượng suy ra:**
   - **Điểm sương (Magnus):** `Td` (°C).
   - **Độ ẩm tuyệt đối:** `AH` (g/m³).
   - **Độ cao ước tính:** từ áp suất và `p0` cấu hình (mặc định `1013.25 hPa`).
   - **Xu hướng áp suất 3 giờ:** phân loại tăng/giảm nhanh/ổn định theo ngưỡng cấu hình.
3. **Phát hiện sự kiện & Chế độ xuất CSV:**
   - Đặt cờ `flags` khi nhiệt độ/độ ẩm/áp suất biến thiên vượt ngưỡng hoặc có mẫu lỗi.
   - Thêm tùy chọn in log dạng CSV qua Monitor để phục vụ thu mẫu cho Giai đoạn 6.
- **Kiểm thử (Monitor):** Monitor in giá trị trước lọc vs sau lọc, điểm sương, độ ẩm tuyệt đối, độ cao; thổi hơi ấm/ẩm vào cảm biến để kiểm tra cờ sự kiện kích hoạt đúng ngưỡng.

#### Giai đoạn 3: Wi-Fi & WebServer nhúng trên ESP32 (`communicate` — Nhánh v1.0)
1. **Kết nối Wi-Fi Station:**
   - Cấu hình SSID/mật khẩu qua `menuconfig` hoặc `sdkconfig.defaults.local` (không hard-code trong source).
   - Tự động kết nối lại khi mất mạng, in IP và RSSI ra Serial Monitor.
2. **HTTP WebServer (`esp_http_server`):**
   - Endpoint `GET /`: Trang web HTML/JS nhúng gọn nhẹ hiển thị thông số thời tiết, đại lượng suy ra, xu hướng áp suất, trạng thái sự kiện và RSSI, tự động cập nhật định kỳ.
   - Endpoint `GET /api/data`: Trả về JSON chuẩn (`id`, `seq`, `t`, `rh`, `p`, `dew`, `ah`, `alt`, `ev`, `rssi`).
3. **Bộ đệm lịch sử ngắn:**
   - Lưu vòng N mẫu gần nhất trong RAM để hiển thị biểu đồ xu hướng trực tiếp trên trang web.
- **Kiểm thử (Monitor + Trình duyệt):** Monitor in IP của ESP32; mở trình duyệt trên máy tính/điện thoại cùng mạng Wi-Fi truy cập `http://<IP>/` thấy số liệu cập nhật mượt và khớp hoàn toàn với log Monitor.

#### Giai đoạn 4: BLE Advertising & Deep Sleep (`communicate`, `power_mgr`)
1. **Nhánh BLE Advertising:**
   - Dùng BLE advertising không kết nối (UUID `0x181A` — Environmental Sensing), gói tin ~10 byte (`temp | rh | press | seq`, nằm gọn trong 31 byte), tên quảng bá `TKADD-node1`.
2. **Quản lý năng lượng (`components/power_mgr`):**
   - Đo thời gian thức từng pha bằng `esp_timer`, lưu/khôi phục bộ đếm `seq` và trạng thái lọc trong RTC memory.
   - Giải phóng ngoại vi/radio trước khi gọi `esp_deep_sleep_start()`.
3. **Chế độ LOGGER:**
   - Chu trình khép kín: `WAKE → đo song song AHT20+BMP280 → lọc & suy ra → kiểm tra sự kiện → phát BLE → lưu RTC → DEEP SLEEP`. (Khi test đặt chu kỳ ngủ 10–15s; khi chạy thực tế đặt 10 phút).
- **Kiểm thử (Monitor + nRF Connect):** Monitor in thời gian thức (ms) và thông báo vào deep sleep; sau 10–15s mạch tự wake với `seq` tăng liên tục. Dùng ứng dụng **nRF Connect** trên điện thoại bắt được gói `0x181A` đúng giá trị đo.

#### Giai đoạn 5: Màn hình LCD ST7789VW (`display`)
1. **Chuyển thể driver:**
   - Lấy `st7789.c` / `st7789.h` từ `~/Projects/ESP32-CAM/DanysnXD/components/display/`, lược bỏ hoàn toàn phụ thuộc `pcf8575`.
   - Cấu hình chân SPI theo sơ đồ TKADD (`CS=8`, `DC=18`, `RST=17`, `MOSI=16`, `CLK=15`), đèn nền nối cố định `3.3V`.
2. **Giao diện hiển thị DEMO:**
   - Vẽ các thông số chính (Nhiệt độ, Độ ẩm, Áp suất, Điểm sương, Xu hướng, IP WebServer / BLE, trạng thái sự kiện) cập nhật 1 Hz khi chạy ở chế độ DEMO (cắm USB).
- **Kiểm thử (LCD + Monitor):** LCD hiển thị đúng màu, đúng hướng, không nhấp nháy; số liệu trên màn hình khớp với Monitor và WebServer.

#### Giai đoạn 6: Phiên đặc trưng hóa offline & Đánh giá năng lượng (`tools/analysis`, `docs/power.md`)
1. **Phiên đặc trưng hóa offline:**
   - Bật chế độ xuất CSV qua Monitor, thu liên tục vài nghìn mẫu, lưu file CSV vào `docs/`.
   - Viết script Python trong `tools/analysis/` để tính độ lệch chuẩn, **PSD/FFT**, **Allan deviation**; dùng kết quả này để chốt tham số tối ưu cho oversampling BMP280, bộ lọc IIR và `α` của EMA.
2. **Đo & ước tính năng lượng (`docs/power.md`):**
   - Đo dòng ngủ (`µA`) bằng **phương pháp xả tụ 470 µF + đồng hồ Aneng M118A** (có hiệu chuẩn qua tải điện trở biết trước).
   - Đo chính xác thời gian từng pha thức (`boot`, `đo`, `xử lý`, `BLE/Wi-Fi`, `tắt`) trực tiếp bằng `esp_timer` trên firmware; kết hợp dòng tiêu thụ tham chiếu từ datasheet ESP32-S3/AHT20/BMP280 để tính `I_tb` và ước tính tuổi thọ cho pin Li-Po 3.7V và CR2032.
   - Ghi chú minh bạch từng con số trong `docs/power.md`: mục nào **[ĐO]** và mục nào **[ƯỚC TÍNH]**.
- **Kiểm thử:** Có đầy đủ biểu đồ FFT/Allan, bảng đánh giá năng lượng hoàn chỉnh phục vụ báo cáo giảng viên.

---

### 3. Lộ trình v2.0 (Sau khi v1.0 hoàn thành)
- Chuyển nhánh Wi-Fi từ WebServer sang **MQTT Client** đẩy dữ liệu lên Broker cloud miễn phí + Dashboard riêng (như `README.md` §6.2), kèm bộ đệm NVS gửi bù khi mất kết nối.
- Bổ sung mạch/chân `DISPLAY_DETECT` và `SENSOR_PWR` để tự động chuyển chế độ và cắt dòng rò cảm biến khi chạy **pin Li-Po 3.7V** dài ngày.

