#include <stdio.h>
#include <stdbool.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/rtc_io.h"
#include "driver/usb_serial_jtag.h"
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
#include "power_mgr.h"
#include "display.h"

static const char *TAG = "tkadd_main";

static bool detect_demo_mode(void)
{
#if defined(CONFIG_TKADD_MODE_DEMO)
    return true;
#elif defined(CONFIG_TKADD_MODE_LOGGER)
    return false;
#else
    /* v2.0 AUTO mode (zero extra wires): USB connected -> DEMO, Battery -> LOGGER */
    bool usb_connected = usb_serial_jtag_is_connected();
    ESP_LOGI(TAG, "AUTO mode detect: USB=%s -> %s",
             usb_connected ? "CONNECTED" : "DISCONNECTED",
             usb_connected ? "DEMO" : "LOGGER");
    return usb_connected;
#endif
}

static void run_logger_cycle(esp_err_t aht_err, esp_err_t bmp_err)
{
    power_phase_timing_t timing = {0};
    timing.t_boot_us = esp_timer_get_time();

    int64_t t0 = esp_timer_get_time();
    if (aht_err == ESP_OK) {
        aht20_start();
    }
    if (bmp_err == ESP_OK) {
        bmp280_start();
    }
    vTaskDelay(pdMS_TO_TICKS(85));

    aht20_data_t aht_data = {0};
    bmp280_data_t bmp_data = {0};
    bool aht_ok = (aht_err == ESP_OK) && (aht20_read(&aht_data) == ESP_OK);
    bool bmp_ok = (bmp_err == ESP_OK) && (bmp280_read(&bmp_data) == ESP_OK);
    timing.t_measure_us = esp_timer_get_time() - t0;

    t0 = esp_timer_get_time();
    env_sample_t sample = {
        .temp_c_x100 = temperature_combine_x100(aht_data.temp_c_x100, aht_ok,
                                                bmp_data.temp_c_x100, bmp_ok),
        .rh_x100 = aht_ok ? humidity_clamp_x100(aht_data.rh_x100) : 0,
        .press_pa_x10 = bmp_ok ? pressure_normalize_pa_x10(bmp_data.press_pa_x10) : 0,
        .t_rel_s = power_mgr_get_rel_time_s(),
        .seq = power_mgr_next_seq(),
        .flags = (!aht_ok || !bmp_ok) ? ENV_FLAG_ERROR : 0,
    };
    analysis_derived_t derived = {0};
    analysis_process(&sample, &derived);
    timing.t_analysis_us = esp_timer_get_time() - t0;

    ESP_LOGI(TAG,
             "[LOGGER #%u t=%lus] T=%.2f C | RH=%.2f %% | P=%.2f hPa | Td=%.2f C | AH=%.2f g/m3 | Alt=%.1f m | flags=0x%02X",
             sample.seq,
             (unsigned long)sample.t_rel_s,
             sample.temp_c_x100 / 100.0,
             sample.rh_x100 / 100.0,
             sample.press_pa_x10 / 1000.0,
             derived.dew_point_c_x100 / 100.0,
             derived.abs_hum_x100 / 100.0,
             derived.altitude_m_x10 / 10.0,
             sample.flags);

    t0 = esp_timer_get_time();
    communicate_ble_advertise_once(&sample, CONFIG_TKADD_BLE_ADV_DURATION_MS);
    timing.t_radio_us = esp_timer_get_time() - t0;

    /* Cleanly deinit sensors/bus and isolate I2C RTC GPIOs to prevent pull-up leakage */
    aht20_deinit();
    bmp280_deinit();
    i2c_bus_deinit();
    if (rtc_gpio_is_valid_gpio(CONFIG_TKADD_I2C_SDA_GPIO)) {
        rtc_gpio_isolate(CONFIG_TKADD_I2C_SDA_GPIO);
    }
    if (rtc_gpio_is_valid_gpio(CONFIG_TKADD_I2C_SCL_GPIO)) {
        rtc_gpio_isolate(CONFIG_TKADD_I2C_SCL_GPIO);
    }

    power_mgr_enter_deep_sleep(CONFIG_TKADD_LOGGER_INTERVAL_S, &timing);
}

static void run_demo_loop(esp_err_t aht_err, esp_err_t bmp_err)
{
    esp_err_t lcd_err = display_init();
    if (lcd_err != ESP_OK) {
        ESP_LOGW(TAG, "LCD init failed (continue without display): %s", esp_err_to_name(lcd_err));
    }

    esp_err_t comm_err = communicate_init();
    if (comm_err == ESP_OK) {
        comm_err = communicate_start();
    }
    if (comm_err == ESP_OK) {
        communicate_mqtt_start();
    } else {
        ESP_LOGE(TAG, "Wi-Fi/WebServer start failed: %s", esp_err_to_name(comm_err));
    }

    uint16_t seq = 0;
    int64_t last_mqtt_us = 0;
#ifdef CONFIG_TKADD_MQTT_PUBLISH_INTERVAL_S
    const int64_t mqtt_interval_us = (int64_t)CONFIG_TKADD_MQTT_PUBLISH_INTERVAL_S * 1000000LL;
#else
    const int64_t mqtt_interval_us = 20000000LL;
#endif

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

        env_sample_t sample = {
            .temp_c_x100 = temperature_combine_x100(aht_data.temp_c_x100, aht_ok,
                                                    bmp_data.temp_c_x100, bmp_ok),
            .rh_x100 = aht_ok ? humidity_clamp_x100(aht_data.rh_x100) : 0,
            .press_pa_x10 = bmp_ok ? pressure_normalize_pa_x10(bmp_data.press_pa_x10) : 0,
            .t_rel_s = (uint32_t)(esp_timer_get_time() / 1000000ULL),
            .seq = ++seq,
            .flags = (!aht_ok || !bmp_ok) ? ENV_FLAG_ERROR : 0,
        };

        analysis_derived_t derived = {0};
        analysis_process(&sample, &derived);

        ESP_LOGI(TAG,
                 "[DEMO #%u t=%lus] T=%.2f C (AHT=%.2f, BMP=%.2f) | RH=%.2f %% | P=%.2f hPa | Td=%.2f C | AH=%.2f g/m3 | Alt=%.1f m | flags=0x%02X",
                 sample.seq,
                 (unsigned long)sample.t_rel_s,
                 sample.temp_c_x100 / 100.0,
                 aht_data.temp_c_x100 / 100.0,
                 bmp_data.temp_c_x100 / 100.0,
                 sample.rh_x100 / 100.0,
                 sample.press_pa_x10 / 1000.0,
                 derived.dew_point_c_x100 / 100.0,
                 derived.abs_hum_x100 / 100.0,
                 derived.altitude_m_x10 / 10.0,
                 sample.flags);

        comm_derived_t comm_d = {
            .dew_point_c_x100 = derived.dew_point_c_x100,
            .abs_hum_x100 = derived.abs_hum_x100,
            .altitude_m_x10 = derived.altitude_m_x10,
            .press_trend = derived.press_trend,
        };
        communicate_update_sample(&sample, &comm_d);

        int64_t now_us = esp_timer_get_time();
        bool is_event = (sample.flags & ENV_FLAG_EVENT) != 0;
        if (last_mqtt_us == 0 || is_event || (now_us - last_mqtt_us) >= mqtt_interval_us) {
            communicate_mqtt_publish(&sample, &comm_d);
            last_mqtt_us = now_us;
        }

        if (lcd_err == ESP_OK) {
            display_info_t disp_info = {
                .dew_point_c_x100 = derived.dew_point_c_x100,
                .abs_hum_x100 = derived.abs_hum_x100,
                .altitude_m_x10 = derived.altitude_m_x10,
                .press_trend = derived.press_trend,
                .rssi = communicate_wifi_get_rssi(),
                .ip_str = communicate_wifi_get_ip(),
            };
            display_update(&sample, &disp_info);
        }

        vTaskDelay(pdMS_TO_TICKS(915)); /* ~1 Hz update rate in DEMO mode */
    }
}

void app_main(void)
{
    esp_chip_info_t chip_info;
    esp_chip_info(&chip_info);

    uint32_t flash_size = 0;
    esp_flash_get_size(NULL, &flash_size);

    ESP_LOGI(TAG, "TKADD v2.0 boot OK | id=%s | %s (%d cores, flash=%lu MB)",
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

    ESP_ERROR_CHECK(power_mgr_init());
    ESP_ERROR_CHECK(analysis_init());

    if (detect_demo_mode()) {
        run_demo_loop(aht_err, bmp_err);
    } else {
        run_logger_cycle(aht_err, bmp_err);
    }
}
