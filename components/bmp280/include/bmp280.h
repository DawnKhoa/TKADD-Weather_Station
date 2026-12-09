#ifndef BMP280_H
#define BMP280_H

#include <stdint.h>
#include "driver/i2c_master.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int32_t  raw_temp;      /**< 20-bit raw temperature */
    int32_t  raw_press;     /**< 20-bit raw pressure */
    int16_t  temp_c_x100;   /**< Compensated temperature in 0.01 degC */
    uint32_t press_pa_x10;  /**< Compensated pressure in 0.1 Pa */
    uint8_t  i2c_addr;      /**< Detected I2C address (0x76 or 0x77) */
} bmp280_data_t;

esp_err_t bmp280_init(i2c_master_bus_handle_t bus);
esp_err_t bmp280_start(void);
esp_err_t bmp280_read(bmp280_data_t *out);
esp_err_t bmp280_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* BMP280_H */
