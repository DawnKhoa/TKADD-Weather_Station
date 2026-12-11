#ifndef COMMUNICATE_H
#define COMMUNICATE_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "sensor_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Optional derived environmental metrics passed to the WebServer.
 *
 * When components/analysis is integrated, main populates this struct and
 * passes it to communicate_update_sample(). Passing NULL is valid and will
 * report 0 for derived fields.
 */
typedef struct {
    int16_t  dew_point_c_x100;  /**< Dew point in 0.01 degC */
    uint16_t abs_hum_x100;      /**< Absolute humidity in 0.01 g/m^3 */
    int32_t  altitude_m_x10;    /**< Estimated altitude in 0.1 m */
    int8_t   press_trend;       /**< -1: falling, 0: steady, 1: rising */
} comm_derived_t;

/**
 * @brief Initialize NVS, TCP/IP stack, Wi-Fi Station, and internal mutex/buffer.
 */
esp_err_t communicate_init(void);

/**
 * @brief Start Wi-Fi Station connection and embedded HTTP WebServer.
 *
 * Connects asynchronously using CONFIG_TKADD_WIFI_SSID / CONFIG_TKADD_WIFI_PASSWORD
 * and auto-reconnects on disconnect.
 */
esp_err_t communicate_start(void);

/**
 * @brief Update the latest environmental sample and append to the RAM ring buffer.
 *
 * @param sample  Pointer to latest env_sample_t (required).
 * @param derived Pointer to derived metrics (optional, may be NULL).
 */
esp_err_t communicate_update_sample(const env_sample_t *sample, const comm_derived_t *derived);

/**
 * @brief Check whether Wi-Fi Station currently has an IP address.
 */
bool communicate_wifi_is_connected(void);

/**
 * @brief Get current Wi-Fi RSSI in dBm (returns 0 if disconnected).
 */
int8_t communicate_wifi_get_rssi(void);

/**
 * @brief Get current IPv4 address string (empty string if disconnected).
 */
const char *communicate_wifi_get_ip(void);

/**
 * @brief Broadcast one non-connectable BLE advertising burst (UUID 0x181A)
 *        for duration_ms, then shut down BLE cleanly before deep sleep.
 */
esp_err_t communicate_ble_advertise_once(const env_sample_t *sample, uint32_t duration_ms);

/**
 * @brief Start MQTT client (v2.0) with NVS offline buffer flush on reconnect.
 */
esp_err_t communicate_mqtt_start(void);

/**
 * @brief Publish sample via MQTT (or buffer in NVS if offline).
 */
esp_err_t communicate_mqtt_publish(const env_sample_t *sample, const comm_derived_t *derived);

/**
 * @brief Stop MQTT client cleanly.
 */
void communicate_mqtt_stop(void);

/**
 * @brief Stop HTTP WebServer and Wi-Fi cleanly (for low-power / deep sleep).
 */
esp_err_t communicate_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* COMMUNICATE_H */
