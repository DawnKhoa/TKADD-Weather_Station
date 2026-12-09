# analysis

Mô-đun xử lý tín hiệu và phân tích dữ liệu:
- Lọc nhiễu **Median (N=5) + EMA** (trạng thái EMA và lịch sử áp suất lưu trong `RTC_DATA_ATTR`).
- Tính đại lượng suy ra: **Điểm sương (Magnus)**, **Độ ẩm tuyệt đối (g/m³)**, **Độ cao ước tính (m)** và **Xu hướng áp suất 3 giờ**.
- Phát hiện sự kiện biến thiên nhanh (`ENV_FLAG_EVENT`).
