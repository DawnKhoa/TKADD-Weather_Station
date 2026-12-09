#include "i2c_bus.h"
#include "esp_log.h"

static const char *TAG = "i2c_bus";
static i2c_master_bus_handle_t s_bus_handle = NULL;

esp_err_t i2c_bus_init(int sda_gpio, int scl_gpio)
{
    if (s_bus_handle != NULL) {
        return ESP_OK;
    }

    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = sda_gpio,
        .scl_io_num = scl_gpio,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };

    esp_err_t err = i2c_new_master_bus(&bus_cfg, &s_bus_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2c_new_master_bus failed: %s", esp_err_to_name(err));
        s_bus_handle = NULL;
        return err;
    }

    ESP_LOGI(TAG, "I2C master initialized (SDA=%d, SCL=%d)", sda_gpio, scl_gpio);
    return ESP_OK;
}

esp_err_t i2c_bus_deinit(void)
{
    if (s_bus_handle == NULL) {
        return ESP_OK;
    }
    esp_err_t err = i2c_del_master_bus(s_bus_handle);
    s_bus_handle = NULL;
    return err;
}

i2c_master_bus_handle_t i2c_bus_get_handle(void)
{
    return s_bus_handle;
}

esp_err_t i2c_bus_scan(void)
{
    if (s_bus_handle == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    int found = 0;
    ESP_LOGI(TAG, "Scanning I2C bus (0x08..0x77)...");
    for (uint8_t addr = 0x08; addr <= 0x77; addr++) {
        if (i2c_master_probe(s_bus_handle, addr, 50) == ESP_OK) {
            ESP_LOGI(TAG, "  Found I2C device at 0x%02X", addr);
            found++;
        }
    }
    ESP_LOGI(TAG, "I2C scan complete: %d device(s) found", found);
    return ESP_OK;
}
