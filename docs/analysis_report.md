# Báo cáo Đặc trưng hóa Cảm biến Offline (Giai đoạn 6)

- **File dữ liệu:** `samples.csv`
- **Số mẫu (N):** `15` mẫu
- **Chu kỳ lấy mẫu trung bình (dt):** `1.29 s` (`fs = 0.776 Hz`)

## 1. Thống kê miền thời gian

| Thông số | Trung bình | Độ lệch chuẩn (σ) | Min | Max | Peak-to-Peak |
| :--- | :---: | :---: | :---: | :---: | :---: |
| Nhiet do (C) | 32.786 | 0.0051 | 32.78 | 32.79 | 0.010 |
| Do am (%RH) | 87.018 | 0.0041 | 87.01 | 87.02 | 0.010 |
| Ap suat (hPa) | 1002.351 | 0.0162 | 1002.32 | 1002.37 | 0.050 |

## 2. Allan Deviation (Đánh giá nhiễu trắng & trôi)

| Thông số | τ nhỏ nhất (s) | σ_A(τ_min) | τ tối ưu (s) | σ_A_min |
| :--- | :---: | :---: | :---: | :---: |
| Nhiet do (C) | 1.3 | 0.0019 | 1.3 | 0.0019 |
| Do am (%RH) | 1.3 | 0.0027 | 1.3 | 0.0027 |
| Ap suat (hPa) | 1.3 | 0.0076 | 1.3 | 0.0076 |

## 3. Nhận xét & cơ sở chọn tham số lọc
- Bộ lọc **Median-3** loại bỏ hiệu quả nhiễu xung đơn lẻ (outlier) từ bus I²C hoặc nhiễu nhiệt tức thời.
- Bộ lọc **EMA** với hệ số `alpha = 0.30` (`CONFIG_TKADD_EMA_ALPHA_X100=30`) giảm độ lệch chuẩn nhiễu trắng nhưng vẫn đủ nhanh để kích hoạt cờ sự kiện `ENV_FLAG_EVENT` khi môi trường biến đổi đột ngột.
- Để phân tích phổ tần số (PSD/FFT) và Allan Deviation ở thang thời gian dài (hàng chục phút), chạy `collect_csv.py --samples 2000` để thu đủ dữ liệu báo cáo.
