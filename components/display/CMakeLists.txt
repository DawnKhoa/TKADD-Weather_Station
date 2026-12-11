idf_component_register(
    SRCS "display.c"
    INCLUDE_DIRS "include"
    REQUIRES sensor_types esp_lcd esp_driver_spi esp_driver_gpio
)
