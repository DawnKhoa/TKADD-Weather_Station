#ifndef DISPLAY_H
#define DISPLAY_H

#include <stdint.h>
#include "esp_err.h"
#include "sensor_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int16_t  dew_point_c_x100;  /**< Dew point in 0.01 degC */
    uint16_t abs_hum_x100;      /**< Absolute humidity in 0.01 g/m^3 */
    int32_t  altitude_m_x10;    /**< Estimated altitude in 0.1 m */
    int8_t   press_trend;       /**< -1: falling, 0: steady, 1: rising */
    int8_t   rssi;              /**< Wi-Fi RSSI in dBm */
    const char *ip_str;         /**< IPv4 string or "Connecting..." */
} display_info_t;

/**
 * @brief Initialize SPI bus and ST7789VW LCD panel (240x320).
 */
esp_err_t display_init(void);

/**
 * @brief Render environmental sample and status on the ST7789VW screen.
 */
esp_err_t display_update(const env_sample_t *sample, const display_info_t *info);

/**
 * @brief Turn off display and release SPI/LCD resources.
 */
esp_err_t display_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* DISPLAY_H */
