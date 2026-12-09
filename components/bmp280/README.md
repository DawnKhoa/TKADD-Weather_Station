# bmp280

Driver cảm biến áp suất & nhiệt độ BMP280:
- Tự động dò địa chỉ `0x76` / `0x77` và kiểm tra Chip ID (`0x58`).
- Dùng **forced mode** (đo một lần rồi tự ngủ), thuật toán bù số nguyên 32-bit theo datasheet Bosch.
