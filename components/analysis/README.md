# analysis

Module xử lý tín hiệu và tính đại lượng suy ra cho dự án **TKADD / LPEnv** (Giai đoạn 2).

- Lọc trung vị (Median-3) + EMA (trạng thái lưu `RTC_DATA_ATTR` giữ qua deep sleep).
- Tính Điểm sương (Magnus), Độ ẩm tuyệt đối (g/m³), Độ cao ước tính (m) và Xu hướng áp suất.
- Phát hiện sự kiện đột biến (nhiệt độ, độ ẩm, áp suất) và bật cờ `ENV_FLAG_EVENT`.
