#ifndef SENSOR_TYPES_H
#define SENSOR_TYPES_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Bit masks for env_sample_t.flags */
#define ENV_FLAG_EVENT    (1U << 0)  /**< Rapid change / threshold event triggered */
#define ENV_FLAG_ERROR    (1U << 1)  /**< Sensor read or CRC error */
#define ENV_FLAG_LOW_BAT  (1U << 2)  /**< Low battery warning */

/**
 * @brief Shared fixed-point environmental measurement sample.
 *
 * Exchanged between driver, analysis, and communication components
 * without direct coupling between components.
 */
typedef struct {
    int16_t  temp_c_x100;   /**< Temperature in 0.01 degC */
    uint16_t rh_x100;       /**< Relative humidity in 0.01 %RH */
    uint32_t press_pa_x10;  /**< Atmospheric pressure in 0.1 Pa */
    uint32_t t_rel_s;       /**< Seconds since system start */
    uint16_t seq;           /**< Monotonic sample sequence number */
    uint8_t  flags;         /**< Status flags (ENV_FLAG_*) */
} env_sample_t;

#ifdef __cplusplus
}
#endif

#endif /* SENSOR_TYPES_H */
