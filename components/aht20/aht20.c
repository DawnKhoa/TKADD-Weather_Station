#include "aht20.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "aht20";
static i2c_master_dev_handle_t s_dev = NULL;

/* AHT20 status bits */
#define AHT20_STATUS_BUSY (1U << 7)
#define AHT20_STATUS_CAL  (1U << 3)

/**
 * @brief Compute AHT20 CRC-8 over data bytes.
 * Polynomial: 0x31 (x^8 + x^5 + x^4 + 1), Initial value: 0xFF.
 */
static uint8_t aht20_crc8(const uint8_t *data, size_t len)
{
    uint8_t crc = 0xFF;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {
            if (crc & 0x80) {
                crc = (uint8_t)((crc << 1) ^ 0x31);
            } else {
                crc <<= 1;
            }
        }
    }
    return crc;
}

esp_err_t aht20_init(i2c_master_bus_handle_t bus)
{
    if (bus == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_dev != NULL) {
        return ESP_OK;
    }

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = AHT20_I2C_ADDR,
        .scl_speed_hz = 100000,
    };
    esp_err_t err = i2c_master_bus_add_device(bus, &dev_cfg, &s_dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to add AHT20 device: %s", esp_err_to_name(err));
        s_dev = NULL;
        return err;
    }

    /* Wait 40 ms after power-on per datasheet, then check calibration bit */
    vTaskDelay(pdMS_TO_TICKS(40));
    uint8_t status_cmd = 0x71;
    uint8_t status = 0;
    err = i2c_master_transmit_receive(s_dev, &status_cmd, 1, &status, 1, 100);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "AHT20 status read failed: %s", esp_err_to_name(err));
        return err;
    }

    if ((status & AHT20_STATUS_CAL) == 0) {
        uint8_t init_cmd[3] = {0xBE, 0x08, 0x00};
        err = i2c_master_transmit(s_dev, init_cmd, sizeof(init_cmd), 100);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "AHT20 calibration init failed: %s", esp_err_to_name(err));
            return err;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    ESP_LOGI(TAG, "AHT20 initialized at 0x%02X (status=0x%02X)", AHT20_I2C_ADDR, status);
    return ESP_OK;
}

esp_err_t aht20_start(void)
{
    if (s_dev == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    /* Trigger measurement: 0xAC, 0x33, 0x00 (requires >= 80 ms before read) */
    uint8_t cmd[3] = {0xAC, 0x33, 0x00};
    return i2c_master_transmit(s_dev, cmd, sizeof(cmd), 100);
}

esp_err_t aht20_read(aht20_data_t *out)
{
    if (s_dev == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    uint8_t buf[7] = {0};
    esp_err_t err = i2c_master_receive(s_dev, buf, sizeof(buf), 100);
    if (err != ESP_OK) {
        return err;
    }

    if (buf[0] & AHT20_STATUS_BUSY) {
        ESP_LOGW(TAG, "AHT20 still busy (status=0x%02X)", buf[0]);
        return ESP_ERR_TIMEOUT;
    }

    uint8_t crc = aht20_crc8(buf, 6);
    if (crc != buf[6]) {
        ESP_LOGE(TAG, "AHT20 CRC mismatch: calc=0x%02X, recv=0x%02X", crc, buf[6]);
        return ESP_ERR_INVALID_CRC;
    }

    /*
     * 20-bit raw humidity S_RH: buf[1][7:0], buf[2][7:0], buf[3][7:4]
     * Physical formula: RH(%) = (S_RH / 2^20) * 100
     * Fixed-point (0.01 %RH): rh_x100 = (S_RH * 10000) / 1048576
     */
    uint32_t raw_rh = ((uint32_t)buf[1] << 12) |
                      ((uint32_t)buf[2] << 4) |
                      ((uint32_t)(buf[3] >> 4) & 0x0F);

    /*
     * 20-bit raw temperature S_T: buf[3][3:0], buf[4][7:0], buf[5][7:0]
     * Physical formula: T(degC) = (S_T / 2^20) * 200 - 50
     * Fixed-point (0.01 degC): temp_c_x100 = (S_T * 20000) / 1048576 - 5000
     */
    uint32_t raw_temp = (((uint32_t)buf[3] & 0x0F) << 16) |
                        ((uint32_t)buf[4] << 8) |
                        (uint32_t)buf[5];

    out->raw_rh = raw_rh;
    out->raw_temp = raw_temp;
    out->rh_x100 = (uint16_t)(((uint64_t)raw_rh * 10000ULL) >> 20);
    out->temp_c_x100 = (int16_t)((((int64_t)raw_temp * 20000LL) >> 20) - 5000LL);

    return ESP_OK;
}

esp_err_t aht20_deinit(void)
{
    if (s_dev == NULL) {
        return ESP_OK;
    }
    esp_err_t err = i2c_master_bus_rm_device(s_dev);
    s_dev = NULL;
    return err;
}
