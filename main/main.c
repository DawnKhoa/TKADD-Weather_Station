#include <stdio.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "sensor_types.h"
#include "i2c_bus.h"
#include "aht20.h"
#include "bmp280.h"
#include "temperature.h"
#include "humidity.h"
#include "pressure.h"
#include "analysis.h"
#include "communicate.h"

static const char *TAG = "tkadd_main";

void app_main(void)
{
    esp_chip_info_t chip_info;
    esp_chip_info(&chip_info);

    uint32_t flash_size = 0;
    esp_flash_get_size(NULL, &flash_size);

    ESP_LOGI(TAG, "TKADD boot OK | id=%s | %s (%d cores, flash=%lu MB)",
             CONFIG_TKADD_DEVICE_ID,
             CONFIG_IDF_TARGET,
             chip_info.cores,
             (unsigned long)(flash_size / (1024 * 1024)));

    ESP_ERROR_CHECK(i2c_bus_init(CONFIG_TKADD_I2C_SDA_GPIO, CONFIG_TKADD_I2C_SCL_GPIO));
    ESP_ERROR_CHECK(i2c_bus_scan());

    i2c_master_bus_handle_t bus = i2c_bus_get_handle();
    esp_err_t aht_err = aht20_init(bus);
    esp_err_t bmp_err = bmp280_init(bus);
    if (aht_err != ESP_OK) {
        ESP_LOGE(TAG, "AHT20 init failed: %s", esp_err_to_name(aht_err));
    }
    if (bmp_err != ESP_OK) {
        ESP_LOGE(TAG, "BMP280 init failed: %s", esp_err_to_name(bmp_err));
    }

    analysis_config_t acfg = {
        .ema_alpha_x100 = (uint8_t)CONFIG_TKADD_EMA_ALPHA_X100,
        .p0_pa_x10 = (uint32_t)CONFIG_TKADD_P0_PA_X10,
        .event_temp_delta_x100 = (int16_t)CONFIG_TKADD_EVENT_TEMP_DELTA_X100,
        .event_rh_delta_x100 = (uint16_t)CONFIG_TKADD_EVENT_RH_DELTA_X100,
        .event_press_delta_pa_x10 = (uint32_t)CONFIG_TKADD_EVENT_PRESS_DELTA_PA_X10,
    };
    ESP_ERROR_CHECK(analysis_init(&acfg));

#ifdef CONFIG_TKADD_MODE_DEMO
    if (communicate_wifi_init() == ESP_OK) {
        ESP_ERROR_CHECK(communicate_webserver_start());
    } else {
        ESP_LOGW(TAG, "Wi-Fi skipped (check CONFIG_TKADD_WIFI_SSID)");
    }
#endif

#ifdef CONFIG_TKADD_CSV_OUTPUT
    printf("seq,t_s,t_raw_c,t_filt_c,rh_raw,rh_filt,p_raw_hpa,p_filt_hpa,dew_c,ah_gm3,alt_m,flags\n");
#endif

    uint16_t seq = 0;
    while (1) {
        if (aht_err == ESP_OK) {
            aht20_start();
        }
        if (bmp_err == ESP_OK) {
            bmp280_start();
        }

        /* AHT20 requires >= 80 ms; both sensors measure in parallel */
        vTaskDelay(pdMS_TO_TICKS(85));

        aht20_data_t aht_data = {0};
        bmp280_data_t bmp_data = {0};
        bool aht_ok = (aht_err == ESP_OK) && (aht20_read(&aht_data) == ESP_OK);
        bool bmp_ok = (bmp_err == ESP_OK) && (bmp280_read(&bmp_data) == ESP_OK);

        env_sample_t raw = {
            .temp_c_x100 = temperature_combine_x100(aht_data.temp_c_x100, aht_ok,
                                                    bmp_data.temp_c_x100, bmp_ok),
            .rh_x100 = aht_ok ? humidity_clamp_x100(aht_data.rh_x100) : 0,
            .press_pa_x10 = bmp_ok ? pressure_normalize_pa_x10(bmp_data.press_pa_x10) : 0,
            .t_rel_s = (uint32_t)(esp_timer_get_time() / 1000000ULL),
            .seq = ++seq,
            .flags = (!aht_ok || !bmp_ok) ? ENV_FLAG_ERROR : 0,
        };

        env_sample_t filt = {0};
        analysis_derived_t derived = {0};
        analysis_process(&raw, &filt, &derived);

#ifdef CONFIG_TKADD_MODE_DEMO
        communicate_webserver_update(&filt, &derived);
#endif

#ifdef CONFIG_TKADD_CSV_OUTPUT
        printf("%u,%lu,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.1f,0x%02X\n",
               filt.seq,
               (unsigned long)filt.t_rel_s,
               raw.temp_c_x100 / 100.0,
               filt.temp_c_x100 / 100.0,
               raw.rh_x100 / 100.0,
               filt.rh_x100 / 100.0,
               raw.press_pa_x10 / 1000.0,
               filt.press_pa_x10 / 1000.0,
               derived.dew_point_c,
               derived.abs_humidity_gm3,
               derived.altitude_m,
               filt.flags);
#else
        char ip_buf[16] = "0.0.0.0";
        communicate_wifi_get_ip(ip_buf, sizeof(ip_buf));
        int8_t rssi = communicate_wifi_get_rssi();
        const char *rssi_warn = (rssi == -127) ? " [DISCONNECTED]"
                              : (rssi < -80)   ? " [CRIT: WEAK]"
                              : (rssi < -70)   ? " [WARN: LOW]"
                                               : "";
        ESP_LOGI(TAG,
                 "[#%u t=%lus] Raw(T=%.2f RH=%.2f P=%.2f) -> Filt(T=%.2f RH=%.2f P=%.2f) | Td=%.2fC AH=%.2fg/m3 Alt=%.1fm Trend=%s ev=%d | WiFi=%s rssi=%d%s",
                 filt.seq,
                 (unsigned long)filt.t_rel_s,
                 raw.temp_c_x100 / 100.0,
                 raw.rh_x100 / 100.0,
                 raw.press_pa_x10 / 1000.0,
                 filt.temp_c_x100 / 100.0,
                 filt.rh_x100 / 100.0,
                 filt.press_pa_x10 / 1000.0,
                 derived.dew_point_c,
                 derived.abs_humidity_gm3,
                 derived.altitude_m,
                 analysis_trend_str(derived.trend_3h),
                 (filt.flags & ENV_FLAG_EVENT) ? 1 : 0,
                 ip_buf,
                 rssi,
                 rssi_warn);
        if (rssi != -127 && rssi < -80) {
            ESP_LOGW(TAG, "RSSI critical (%d dBm): check DIY antenna alignment/connection", rssi);
        }
#endif

        vTaskDelay(pdMS_TO_TICKS(1915));
    }
}
