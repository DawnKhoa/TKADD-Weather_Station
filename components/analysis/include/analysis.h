#ifndef ANALYSIS_H
#define ANALYSIS_H

#include <stdint.h>
#include "esp_err.h"
#include "sensor_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PRESS_TREND_UNKNOWN = 0,
    PRESS_TREND_STEADY,
    PRESS_TREND_RISING_FAST,
    PRESS_TREND_FALLING_FAST,
} press_trend_t;

typedef struct {
    float dew_point_c;      /**< Magnus dew point (degC) */
    float abs_humidity_gm3; /**< Absolute humidity (g/m^3) */
    float altitude_m;       /**< Estimated altitude (m) */
    press_trend_t trend_3h; /**< 3-hour pressure trend */
} analysis_derived_t;

typedef struct {
    uint8_t  ema_alpha_x100;         /**< EMA alpha * 100 (1..100) */
    uint32_t p0_pa_x10;              /**< Sea-level reference pressure (0.1 Pa) */
    int16_t  event_temp_delta_x100;  /**< Event threshold for |dT| (0.01 degC) */
    uint16_t event_rh_delta_x100;    /**< Event threshold for |dRH| (0.01 %RH) */
    uint32_t event_press_delta_pa_x10; /**< Event threshold for |dP| (0.1 Pa) */
} analysis_config_t;

esp_err_t analysis_init(const analysis_config_t *cfg);
esp_err_t analysis_process(const env_sample_t *raw_in,
                           env_sample_t *filtered_out,
                           analysis_derived_t *derived_out);
const char *analysis_trend_str(press_trend_t trend);

#ifdef __cplusplus
}
#endif

#endif /* ANALYSIS_H */
