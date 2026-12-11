# display

Module hiển thị màn hình LCD **ST7789VW** (QVGA SPI) cho dự án **TKADD / LPEnv** (Giai đoạn 5).

- Chân SPI mặc định theo sơ đồ TKADD (`Kconfig.projbuild`): `CS=8`, `DC=18`, `RST=17`, `MOSI=16`, `CLK=15`, đèn nền nối `3.3V`.
- Dùng `esp_lcd` (`esp_lcd_new_panel_st7789`) kết hợp font bitmap 5x7 nhúng (scale 1x/2x/3x), vẽ từng vùng cập nhật nên không nhấp nháy.
- Chỉ kích hoạt ở chế độ **DEMO** (`CONFIG_TKADD_MODE_DEMO`), hiển thị Nhiệt độ, Độ ẩm, Áp suất, Điểm sương, Độ ẩm tuyệt đối, Độ cao/Xu hướng, IP WebServer và RSSI.
