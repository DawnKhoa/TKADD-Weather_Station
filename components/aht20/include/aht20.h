#ifndef AHT20_H
#define AHT20_H

#include <stdint.h>
#include "driver/i2c_master.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AHT20_I2C_ADDR 0x38

typedef struct {
    uint32_t raw_rh;       /**< 20-bit raw humidity */
    uint32_t raw_temp;     /**< 20-bit raw temperature */
    int16_t  temp_c_x100;  /**< Temperature in 0.01 degC */
    uint16_t rh_x100;      /**< Relative humidity in 0.01 %RH */
} aht20_data_t;

esp_err_t aht20_init(i2c_master_bus_handle_t bus);
esp_err_t aht20_start(void);
esp_err_t aht20_read(aht20_data_t *out);
esp_err_t aht20_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* AHT20_H */
