#ifndef TEMPERATURE_H
#define TEMPERATURE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Combine/normalize temperature from AHT20 and BMP280 (0.01 degC).
 */
int16_t temperature_combine_x100(int16_t aht20_c_x100, bool aht_ok,
                                 int16_t bmp280_c_x100, bool bmp_ok);

#ifdef __cplusplus
}
#endif

#endif /* TEMPERATURE_H */
