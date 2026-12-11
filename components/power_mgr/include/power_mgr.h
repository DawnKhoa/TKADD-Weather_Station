#ifndef POWER_MGR_H
#define POWER_MGR_H

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int64_t t_boot_us;
    int64_t t_measure_us;
    int64_t t_analysis_us;
    int64_t t_radio_us;
} power_phase_timing_t;

/**
 * @brief Initialize power manager and log wakeup cause.
 */
esp_err_t power_mgr_init(void);

/**
 * @brief Get and increment monotonic sample sequence number (preserved in RTC RAM).
 */
uint16_t power_mgr_next_seq(void);

/**
 * @brief Get approximate elapsed system time in seconds across deep sleep cycles.
 */
uint32_t power_mgr_get_rel_time_s(void);

/**
 * @brief Log awake phase timings (ms) and enter deep sleep for interval_s seconds.
 */
void power_mgr_enter_deep_sleep(uint32_t interval_s, const power_phase_timing_t *timing);

#ifdef __cplusplus
}
#endif

#endif /* POWER_MGR_H */
