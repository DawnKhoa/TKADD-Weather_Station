# power_mgr

Module quản lý năng lượng và trạng thái RTC cho dự án **TKADD / LPEnv** (Giai đoạn 4).

- Lưu/khôi phục bộ đếm mẫu `seq` và thời gian tương đối `t_rel_s` qua Deep Sleep bằng `RTC_DATA_ATTR`.
- Đo chính xác thời gian từng pha thức (`boot`, `measure`, `analysis`, `radio`) bằng `esp_timer_get_time()` phục vụ đánh giá năng lượng (`docs/power.md`).
- Đưa ESP32-S3 vào Deep Sleep theo chu kỳ `interval_s`.
