#include "power_mgr.h"

#include "esp_attr.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_timer.h"

static const char *TAG = "tkadd_pwr";

static RTC_DATA_ATTR uint16_t s_rtc_seq = 0;
static RTC_DATA_ATTR uint32_t s_rtc_rel_s = 0;
static RTC_DATA_ATTR uint32_t s_rtc_boot_count = 0;

esp_err_t power_mgr_init(void)
{
    s_rtc_boot_count++;
    esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
    ESP_LOGI(TAG, "Wake #%lu | cause=%d | rtc_seq=%u | rtc_t=%lus",
             (unsigned long)s_rtc_boot_count,
             (int)cause,
             s_rtc_seq,
             (unsigned long)s_rtc_rel_s);
    return ESP_OK;
}

uint16_t power_mgr_next_seq(void)
{
    return ++s_rtc_seq;
}

uint32_t power_mgr_get_rel_time_s(void)
{
    return s_rtc_rel_s + (uint32_t)(esp_timer_get_time() / 1000000ULL);
}

void power_mgr_enter_deep_sleep(uint32_t interval_s, const power_phase_timing_t *timing)
{
    int64_t total_us = esp_timer_get_time();
    if (timing != NULL) {
        ESP_LOGI(TAG, "Phase timings (ms): boot=%.1f | measure=%.1f | analysis=%.1f | radio=%.1f | total=%.1f",
                 timing->t_boot_us / 1000.0,
                 timing->t_measure_us / 1000.0,
                 timing->t_analysis_us / 1000.0,
                 timing->t_radio_us / 1000.0,
                 total_us / 1000.0);
    }

    s_rtc_rel_s += (uint32_t)(total_us / 1000000ULL) + interval_s;
    ESP_LOGI(TAG, "Entering deep sleep for %lu s...", (unsigned long)interval_s);

    esp_sleep_enable_timer_wakeup((uint64_t)interval_s * 1000000ULL);
    esp_deep_sleep_start();
}
