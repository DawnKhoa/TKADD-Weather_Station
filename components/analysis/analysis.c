#include "analysis.h"

#include <math.h>
#include <stdbool.h>
#include "sdkconfig.h"
#include "esp_attr.h"

#ifndef CONFIG_TKADD_EMA_ALPHA_X100
#define CONFIG_TKADD_EMA_ALPHA_X100 30
#endif

/* Physical constants (README §5.3) */
#define MAGNUS_A        17.62f
#define MAGNUS_B        243.12f     /* degC */
#define SEA_LEVEL_HPA   1013.25f    /* hPa */

/* Event detection thresholds (step change vs previous filtered value) */
#define EVENT_TEMP_DELTA_X100   150   /* 1.50 degC jump */
#define EVENT_RH_DELTA_X100     500   /* 5.00 %RH jump */
#define EVENT_PRESS_DELTA_X10   1500  /* 1.50 hPa (150 Pa) jump */

/* Pressure trend threshold (hPa difference vs baseline) */
#define TREND_PRESS_DELTA_X10   500   /* 0.50 hPa */

/* Preserved across deep sleep */
static RTC_DATA_ATTR bool s_ema_ready = false;
static RTC_DATA_ATTR float s_ema_t = 0.0f;
static RTC_DATA_ATTR float s_ema_rh = 0.0f;
static RTC_DATA_ATTR float s_ema_p = 0.0f;
static RTC_DATA_ATTR uint32_t s_press_ref_x10 = 0;

/* Short 3-sample median window (RAM) */
static int16_t  s_win_t[3];
static uint16_t s_win_rh[3];
static uint32_t s_win_p[3];
static uint8_t  s_win_count = 0;
static uint8_t  s_win_idx = 0;

static int32_t median3_i32(int32_t a, int32_t b, int32_t c)
{
    if ((a >= b && a <= c) || (a <= b && a >= c)) return a;
    if ((b >= a && b <= c) || (b <= a && b >= c)) return b;
    return c;
}

esp_err_t analysis_init(void)
{
    s_win_count = 0;
    s_win_idx = 0;
    return ESP_OK;
}

esp_err_t analysis_process(env_sample_t *sample, analysis_derived_t *derived)
{
    if (sample == NULL || derived == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    /* 1. Median-3 filter to reject single-sample spikes */
    s_win_t[s_win_idx] = sample->temp_c_x100;
    s_win_rh[s_win_idx] = sample->rh_x100;
    s_win_p[s_win_idx] = sample->press_pa_x10;
    s_win_idx = (s_win_idx + 1) % 3;
    if (s_win_count < 3) {
        s_win_count++;
    }

    int16_t  med_t = sample->temp_c_x100;
    uint16_t med_rh = sample->rh_x100;
    uint32_t med_p = sample->press_pa_x10;
    if (s_win_count == 3) {
        med_t = (int16_t)median3_i32(s_win_t[0], s_win_t[1], s_win_t[2]);
        med_rh = (uint16_t)median3_i32(s_win_rh[0], s_win_rh[1], s_win_rh[2]);
        med_p = (uint32_t)median3_i32((int32_t)s_win_p[0], (int32_t)s_win_p[1], (int32_t)s_win_p[2]);
    }

    /* 2. Event detection against previous EMA before updating */
    if (s_ema_ready) {
        float dt = fabsf((float)med_t - s_ema_t);
        float drh = fabsf((float)med_rh - s_ema_rh);
        float dp = fabsf((float)med_p - s_ema_p);
        if (dt >= EVENT_TEMP_DELTA_X100 || drh >= EVENT_RH_DELTA_X100 || dp >= EVENT_PRESS_DELTA_X10) {
            sample->flags |= ENV_FLAG_EVENT;
        }
    }

    /* 3. EMA smoothing */
    float alpha = CONFIG_TKADD_EMA_ALPHA_X100 / 100.0f;
    if (!s_ema_ready) {
        s_ema_t = (float)med_t;
        s_ema_rh = (float)med_rh;
        s_ema_p = (float)med_p;
        s_press_ref_x10 = med_p;
        s_ema_ready = true;
    } else {
        s_ema_t = alpha * (float)med_t + (1.0f - alpha) * s_ema_t;
        s_ema_rh = alpha * (float)med_rh + (1.0f - alpha) * s_ema_rh;
        s_ema_p = alpha * (float)med_p + (1.0f - alpha) * s_ema_p;
    }

    sample->temp_c_x100 = (int16_t)lroundf(s_ema_t);
    sample->rh_x100 = (uint16_t)lroundf(s_ema_rh);
    sample->press_pa_x10 = (uint32_t)lroundf(s_ema_p);

    /* 4. Derived physical quantities */
    float t_c = sample->temp_c_x100 / 100.0f;
    float rh = sample->rh_x100 / 100.0f;
    float p_hpa = sample->press_pa_x10 / 1000.0f;

    /* Dew point (Magnus formula) */
    if (rh > 0.1f) {
        float gamma = logf(rh / 100.0f) + (MAGNUS_A * t_c) / (MAGNUS_B + t_c);
        float td = (MAGNUS_B * gamma) / (MAGNUS_A - gamma);
        derived->dew_point_c_x100 = (int16_t)lroundf(td * 100.0f);
    } else {
        derived->dew_point_c_x100 = 0;
    }

    /* Absolute humidity (g/m^3) */
    float ah = 6.112f * expf((17.67f * t_c) / (t_c + 243.5f)) * rh * 2.1674f / (273.15f + t_c);
    derived->abs_hum_x100 = (ah > 0.0f) ? (uint16_t)lroundf(ah * 100.0f) : 0;

    /* Barometric altitude (m) */
    if (p_hpa > 100.0f) {
        float alt = 44330.0f * (1.0f - powf(p_hpa / SEA_LEVEL_HPA, 1.0f / 5.255f));
        derived->altitude_m_x10 = (int32_t)lroundf(alt * 10.0f);
    } else {
        derived->altitude_m_x10 = 0;
    }

    /* Pressure trend vs reference */
    int32_t dp_ref = (int32_t)sample->press_pa_x10 - (int32_t)s_press_ref_x10;
    if (dp_ref > TREND_PRESS_DELTA_X10) {
        derived->press_trend = 1;
    } else if (dp_ref < -TREND_PRESS_DELTA_X10) {
        derived->press_trend = -1;
    } else {
        derived->press_trend = 0;
    }

    return ESP_OK;
}
