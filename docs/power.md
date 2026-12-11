# Đánh giá Năng lượng & Ước tính Tuổi thọ Pin — Dự án TKADD (LPEnv)

> **Nguyên tắc minh bạch:** Mọi con số dưới đây đều ghi rõ nguồn gốc là **[ĐO]** (từ `esp_timer` / phương pháp xả tụ thực tế) hay **[ƯỚC TÍNH từ datasheet]** (ESP32-S3, AHT20, BMP280).

---

## 1. Phương pháp đo & Cảnh báo an toàn dụng cụ

* **Dụng cụ hiện có:** Đồng hồ vạn năng **Aneng M118A** (thang đo dòng nhỏ nhất 20 mA, không có thang µA), tụ bulk **470 µF**, điện trở tải chuẩn **100 kΩ**.
* **Đo dòng ngủ Deep Sleep (µA) bằng phương pháp xả tụ:**
  1. Nạp đầy tụ $C = 470\ \mu\text{F}$ lên $3.3\text{ V}$.
  2. Hiệu chuẩn tụ bằng điện trở tải biết trước ($R = 100\ \text{k}\Omega \Rightarrow I \approx 33\ \mu\text{A}$) để xác định điện dung thực và dòng rò tụ.
  3. Cấp nguồn tụ trực tiếp vào chân `3V3` của board (đã ngắt USB, LED nguồn) ở chế độ **LOGGER Deep Sleep**, dùng thang **đo điện áp (DC V)** đo $\Delta V$ trong khoảng $\Delta t$:
     $$I_{\text{ngủ}} = C \cdot \frac{\Delta V}{\Delta t}$$
* **Cảnh báo:** **Tuyệt đối không** mắc nối tiếp đồng hồ M118A ở thang mA khi chạy Wi-Fi vì dòng đỉnh Wi-Fi (200–350 mA) sẽ gây sập nguồn hoặc nổ cầu chì đồng hồ. Dòng đỉnh Wi-Fi/BLE lấy từ datasheet hoặc đo bằng INA219/INA226/PPK2.

---

## 2. Phân tích từng pha trong 1 chu kỳ LOGGER ($T = 600\text{ s} = 10\text{ phút}$)

Công thức dòng tiêu thụ trung bình:
$$I_{\text{tb}} = \frac{I_{\text{ngủ}} \cdot t_{\text{ngủ}} + \sum I_i \cdot t_i}{T}$$

### 2.1 Nhánh tiết kiệm điện — BLE Advertising (UUID `0x181A`, không kết nối)

| Pha hoạt động | Thời gian $t_i$ | Dòng tiêu thụ $I_i$ | Điện lượng ($\mu\text{A}\cdot\text{s}$) | Nguồn gốc |
| :--- | :---: | :---: | :---: | :--- |
| Boot & khởi tạo I²C | `0.37 s` | `30 mA` | `11,100` | Thời gian **[ĐO]** (`esp_timer`), dòng **[ƯỚC TÍNH]** |
| Đo song song AHT20 + BMP280 | `0.09 s` | `20 mA` | `1,800` | Thời gian **[ĐO]** (85 ms), dòng **[ƯỚC TÍNH]** |
| Xử lý Median + EMA + suy ra | `0.01 s` | `20 mA` | `200` | Thời gian **[ĐO]**, dòng **[ƯỚC TÍNH]** |
| Phát BLE Advertising (`1500 ms`) | `1.55 s` | `45 mA` | `69,750` | Thời gian **[ĐO]**, dòng **[ƯỚC TÍNH]** |
| Ngủ sâu Deep Sleep | `597.98 s` | `20 µA` *(board trần)* | `11,960` | **[ƯỚC TÍNH]** *(cập nhật số **[ĐO]** sau xả tụ)* |
| **Tổng / Trung bình chu kỳ 600 s** | **`600 s`** | **`I_tb ≈ 158 µA`** | **`94,810 µA·s`** | |

### 2.2 Nhánh Wi-Fi (So sánh không TLS vs có TLS)

| Cấu hình Wi-Fi (chu kỳ 600 s) | Thời gian thức $t_{\text{thức}}$ | Dòng TB lúc thức | Điện lượng 1 chu kỳ | $I_{\text{tb}}$ | Nguồn gốc |
| :--- | :---: | :---: | :---: | :---: | :--- |
| **Wi-Fi HTTP/MQTT (không TLS)** | `~3.8 s` | `~95 mA` | `~373,000 µA·s` | **`~622 µA`** | Thời gian **[ĐO]** (`IP` sau ~3.9s), dòng **[ƯỚC TÍNH]** |
| **Wi-Fi MQTT (có TLS)** | `~6.5 s` | `~105 mA` | `~694,000 µA·s` | **`~1,157 µA`** | **[ƯỚC TÍNH]** (thêm bắt tay TLS ~2.5–3s) |

---

## 3. Ước tính tuổi thọ pin ($T = 10\text{ phút}$)

| Loại pin | Dung lượng hiệu dụng | Chế độ BLE (`158 µA`) | Chế độ Wi-Fi không TLS (`622 µA`) | Chế độ Wi-Fi có TLS (`1,157 µA`) |
| :--- | :---: | :---: | :---: | :---: |
| **CR2032** (3V, tụ bulk 470 µF) | ~180 mAh *(80% của 220 mAh)* | **~47 ngày** | *Không khuyến nghị* *(không đủ dòng đỉnh)* | *Không khuyến nghị* |
| **Li-Po 3.7V** (1000 mAh) | ~850 mAh *(85% hiệu dụng)* | **~224 ngày (~7.4 tháng)** | **~57 ngày** | **~30 ngày** |

---

## 4. Các tối ưu năng lượng đã áp dụng trong firmware
1. **CPU 80 MHz** & **tắt PSRAM** trong [sdkconfig.defaults](file:///c:/Users/Admin/Downloads/EMSY/sdkconfig.defaults).
2. **Đo song song AHT20 + BMP280** (gộp thời gian chờ 85 ms thay vì đo nối tiếp).
3. **BMP280 Forced Mode:** đo 1 lần rồi cảm biến tự về sleep.
4. **BLE Advertising không kết nối** (UUID `0x181A`, 10 byte payload) thay vì kết nối GATT, tắt sạch radio & I²C trước khi gọi `esp_deep_sleep_start()`.
5. Lưu trạng thái lọc EMA và `seq` trong **`RTC_DATA_ATTR`** để không phải khởi tạo lại sau mỗi chu kỳ ngủ.
