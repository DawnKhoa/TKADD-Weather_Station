#ifndef ANALYSIS_H
#define ANALYSIS_H

#include <stdint.h>
#include "esp_err.h"
#include "sensor_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int16_t  dew_point_c_x100;  /**< Dew point in 0.01 degC (Magnus) */
    uint16_t abs_hum_x100;      /**< Absolute humidity in 0.01 g/m^3 */
    int32_t  altitude_m_x10;    /**< Estimated altitude in 0.1 m (p0 = 1013.25 hPa) */
    int8_t   press_trend;       /**< -1: falling, 0: steady, 1: rising */
} analysis_derived_t;

/**
 * @brief Initialize analysis state (preserves RTC state across deep sleep).
 */
esp_err_t analysis_init(void);

/**
 * @brief Filter raw sample (Median + EMA), compute derived metrics, and set event flag.
 *
 * @param sample  In/Out environmental sample (filtered values written back; ENV_FLAG_EVENT updated).
 * @param derived Output derived metrics.
 */
esp_err_t analysis_process(env_sample_t *sample, analysis_derived_t *derived);

#ifdef __cplusplus
}
#endif

#endif /* ANALYSIS_H */
