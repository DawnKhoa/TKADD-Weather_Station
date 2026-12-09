#ifndef I2C_BUS_H
#define I2C_BUS_H

#include "driver/i2c_master.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize the shared I2C master bus.
 *
 * @param sda_gpio GPIO number for I2C SDA.
 * @param scl_gpio GPIO number for I2C SCL.
 * @return esp_err_t ESP_OK on success.
 */
esp_err_t i2c_bus_init(int sda_gpio, int scl_gpio);

/**
 * @brief Deinitialize the shared I2C master bus.
 *
 * @return esp_err_t ESP_OK on success.
 */
esp_err_t i2c_bus_deinit(void);

/**
 * @brief Get the underlying I2C master bus handle.
 *
 * @return i2c_master_bus_handle_t Bus handle, or NULL if not initialized.
 */
i2c_master_bus_handle_t i2c_bus_get_handle(void);

/**
 * @brief Scan 7-bit I2C addresses (0x08..0x77) and log found devices.
 *
 * @return esp_err_t ESP_OK on success, ESP_ERR_INVALID_STATE if not initialized.
 */
esp_err_t i2c_bus_scan(void);

#ifdef __cplusplus
}
#endif

#endif /* I2C_BUS_H */
