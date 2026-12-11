idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES sensor_types esp_system spi_flash i2c_bus aht20 bmp280 temperature humidity pressure esp_timer analysis communicate power_mgr display esp_driver_usb_serial_jtag esp_driver_gpio
)
