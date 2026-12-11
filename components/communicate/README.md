# communicate

Module truyền thông cho dự án **TKADD / LPEnv**.

## Giai đoạn 3 (v1.0 — Wi-Fi Station + HTTP WebServer nhúng)
- Kết nối Wi-Fi Station từ cấu hình `menuconfig` / `sdkconfig.defaults.local` (không hard-code).
- Tự động kết nối lại khi mất mạng, in IP và RSSI ra Serial Monitor.
- HTTP WebServer (`esp_http_server`):
  - `GET /`: Dashboard HTML/JS/Canvas nhúng, tự động cập nhật mỗi 2 giây, hiển thị thông số hiện tại và biểu đồ lịch sử từ bộ đệm vòng trong RAM.
  - `GET /api/data`: Trả về JSON gồm thông số hiện tại (`id`, `seq`, `t`, `rh`, `p`, `dew`, `ah`, `alt`, `trend`, `ev`, `rssi`) và mảng `history`.
