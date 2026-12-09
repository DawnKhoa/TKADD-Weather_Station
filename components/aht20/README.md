# aht20

Driver cảm biến nhiệt độ & độ ẩm AHT20 (`0x38`):
- Tách `aht20_start()` (`0xAC 0x33 0x00`) và `aht20_read()` (chờ ≥ 80 ms).
- Kiểm tra CRC-8 (đa thức `0x31`, init `0xFF`) và chuyển đổi 20-bit sang fixed-point (`0.01 °C`, `0.01 %RH`).
