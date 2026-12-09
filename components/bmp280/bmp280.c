#include "bmp280.h"
#include "esp_log.h"

static const char *TAG = "bmp280";

#define BMP280_REG_CALIB_START 0x88
#define BMP280_REG_ID          0xD0
#define BMP280_REG_STATUS      0xF3
#define BMP280_REG_CTRL_MEAS   0xF4
#define BMP280_REG_CONFIG      0xF5
#define BMP280_REG_PRESS_MSB   0xF7
#define BMP280_CHIP_ID         0x58

/* Oversampling x1 for T and P, forced mode (0x01) */
#define BMP280_OSRS_T_1X       (1U << 5)
#define BMP280_OSRS_P_1X       (1U << 2)
#define BMP280_MODE_FORCED     0x01U

typedef struct {
    uint16_t dig_T1;
    int16_t  dig_T2;
    int16_t  dig_T3;
    uint16_t dig_P1;
    int16_t  dig_P2;
    int16_t  dig_P3;
    int16_t  dig_P4;
    int16_t  dig_P5;
    int16_t  dig_P6;
    int16_t  dig_P7;
    int16_t  dig_P8;
    int16_t  dig_P9;
} bmp280_calib_t;

static i2c_master_dev_handle_t s_dev = NULL;
static uint8_t s_addr = 0;
static bmp280_calib_t s_calib = {0};

static esp_err_t bmp280_read_reg(uint8_t reg, uint8_t *buf, size_t len)
{
    return i2c_master_transmit_receive(s_dev, &reg, 1, buf, len, 100);
}

static esp_err_t bmp280_write_reg(uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = {reg, val};
    return i2c_master_transmit(s_dev, buf, sizeof(buf), 100);
}

static uint16_t u16_le(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static int16_t s16_le(const uint8_t *p)
{
    return (int16_t)u16_le(p);
}

esp_err_t bmp280_init(i2c_master_bus_handle_t bus)
{
    if (bus == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_dev != NULL) {
        return ESP_OK;
    }

    const uint8_t candidates[2] = {0x76, 0x77};
    uint8_t found_addr = 0;
    for (int i = 0; i < 2; i++) {
        if (i2c_master_probe(bus, candidates[i], 50) == ESP_OK) {
            found_addr = candidates[i];
            break;
        }
    }

    if (found_addr == 0) {
        ESP_LOGE(TAG, "BMP280 not found at 0x76 or 0x77");
        return ESP_ERR_NOT_FOUND;
    }

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = found_addr,
        .scl_speed_hz = 100000,
    };
    esp_err_t err = i2c_master_bus_add_device(bus, &dev_cfg, &s_dev);
    if (err != ESP_OK) {
        s_dev = NULL;
        return err;
    }
    s_addr = found_addr;

    uint8_t chip_id = 0;
    err = bmp280_read_reg(BMP280_REG_ID, &chip_id, 1);
    if (err != ESP_OK || chip_id != BMP280_CHIP_ID) {
        ESP_LOGE(TAG, "Unexpected chip ID: 0x%02X (expected 0x%02X)", chip_id, BMP280_CHIP_ID);
        bmp280_deinit();
        return ESP_ERR_INVALID_RESPONSE;
    }

    /* Read 24 bytes of factory calibration coefficients (0x88..0x9F) */
    uint8_t cal[24] = {0};
    err = bmp280_read_reg(BMP280_REG_CALIB_START, cal, sizeof(cal));
    if (err != ESP_OK) {
        bmp280_deinit();
        return err;
    }

    s_calib.dig_T1 = u16_le(&cal[0]);
    s_calib.dig_T2 = s16_le(&cal[2]);
    s_calib.dig_T3 = s16_le(&cal[4]);
    s_calib.dig_P1 = u16_le(&cal[6]);
    s_calib.dig_P2 = s16_le(&cal[8]);
    s_calib.dig_P3 = s16_le(&cal[10]);
    s_calib.dig_P4 = s16_le(&cal[12]);
    s_calib.dig_P5 = s16_le(&cal[14]);
    s_calib.dig_P6 = s16_le(&cal[16]);
    s_calib.dig_P7 = s16_le(&cal[18]);
    s_calib.dig_P8 = s16_le(&cal[20]);
    s_calib.dig_P9 = s16_le(&cal[22]);

    /* IIR filter off initially; tuned later in Stage 6 characterization */
    err = bmp280_write_reg(BMP280_REG_CONFIG, 0x00);
    if (err != ESP_OK) {
        bmp280_deinit();
        return err;
    }

    ESP_LOGI(TAG, "BMP280 initialized at 0x%02X (chip_id=0x%02X)", s_addr, chip_id);
    return ESP_OK;
}

esp_err_t bmp280_start(void)
{
    if (s_dev == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    /* Trigger one-shot forced-mode measurement, then sensor returns to sleep */
    uint8_t ctrl = BMP280_OSRS_T_1X | BMP280_OSRS_P_1X | BMP280_MODE_FORCED;
    return bmp280_write_reg(BMP280_REG_CTRL_MEAS, ctrl);
}

esp_err_t bmp280_read(bmp280_data_t *out)
{
    if (s_dev == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    uint8_t status = 0;
    esp_err_t err = bmp280_read_reg(BMP280_REG_STATUS, &status, 1);
    if (err != ESP_OK) {
        return err;
    }
    if (status & (1U << 3)) {
        ESP_LOGW(TAG, "BMP280 measurement still in progress");
        return ESP_ERR_TIMEOUT;
    }

    /* Burst read 0xF7..0xFC: press[19:0], temp[19:0] */
    uint8_t raw[6] = {0};
    err = bmp280_read_reg(BMP280_REG_PRESS_MSB, raw, sizeof(raw));
    if (err != ESP_OK) {
        return err;
    }

    int32_t adc_P = ((int32_t)raw[0] << 12) | ((int32_t)raw[1] << 4) | ((int32_t)raw[2] >> 4);
    int32_t adc_T = ((int32_t)raw[3] << 12) | ((int32_t)raw[4] << 4) | ((int32_t)raw[5] >> 4);

    /*
     * Bosch 32-bit integer temperature compensation:
     * Computes t_fine (shared with pressure compensation) and T in 0.01 degC.
     */
    int32_t var1 = ((((adc_T >> 3) - ((int32_t)s_calib.dig_T1 << 1))) * ((int32_t)s_calib.dig_T2)) >> 11;
    int32_t var2 = (((((adc_T >> 4) - ((int32_t)s_calib.dig_T1)) *
                      ((adc_T >> 4) - ((int32_t)s_calib.dig_T1))) >> 12) *
                    ((int32_t)s_calib.dig_T3)) >> 14;
    int32_t t_fine = var1 + var2;
    int32_t temp_c_x100 = (t_fine * 5 + 128) >> 8;

    /*
     * Bosch 32-bit integer pressure compensation:
     * Uses t_fine to compensate thermal drift; outputs Pa (converted to 0.1 Pa).
     */
    int32_t p_var1 = (t_fine >> 1) - (int32_t)64000;
    int32_t p_var2 = (((p_var1 >> 2) * (p_var1 >> 2)) >> 11) * ((int32_t)s_calib.dig_P6);
    p_var2 = p_var2 + ((p_var1 * ((int32_t)s_calib.dig_P5)) << 1);
    p_var2 = (p_var2 >> 2) + (((int32_t)s_calib.dig_P4) << 16);
    p_var1 = (((s_calib.dig_P3 * (((p_var1 >> 2) * (p_var1 >> 2)) >> 13)) >> 3) +
              ((((int32_t)s_calib.dig_P2) * p_var1) >> 1)) >> 18;
    p_var1 = ((((32768 + p_var1)) * ((int32_t)s_calib.dig_P1)) >> 15);

    uint32_t press_pa = 0;
    if (p_var1 != 0) {
        uint32_t p = (((uint32_t)(((int32_t)1048576) - adc_P) - (p_var2 >> 12))) * 3125U;
        if (p < 0x80000000U) {
            p = (p << 1) / ((uint32_t)p_var1);
        } else {
            p = (p / (uint32_t)p_var1) * 2U;
        }
        p_var1 = (((int32_t)s_calib.dig_P9) * ((int32_t)(((p >> 3) * (p >> 3)) >> 13))) >> 12;
        p_var2 = (((int32_t)(p >> 2)) * ((int32_t)s_calib.dig_P8)) >> 13;
        press_pa = (uint32_t)((int32_t)p + ((p_var1 + p_var2 + s_calib.dig_P7) >> 4));
    }

    out->raw_temp = adc_T;
    out->raw_press = adc_P;
    out->temp_c_x100 = (int16_t)temp_c_x100;
    out->press_pa_x10 = press_pa * 10U;
    out->i2c_addr = s_addr;

    return ESP_OK;
}

esp_err_t bmp280_deinit(void)
{
    if (s_dev == NULL) {
        return ESP_OK;
    }
    esp_err_t err = i2c_master_bus_rm_device(s_dev);
    s_dev = NULL;
    s_addr = 0;
    return err;
}
