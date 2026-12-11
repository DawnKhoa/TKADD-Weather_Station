#include "communicate.h"

#include <string.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "nvs_flash.h"

static const char *TAG = "tkadd_ble";

#ifdef CONFIG_BT_NIMBLE_ENABLED
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"

static SemaphoreHandle_t s_ble_sync_sem = NULL;
static uint8_t s_own_addr_type = BLE_OWN_ADDR_PUBLIC;

static void ble_on_sync(void)
{
    int rc = ble_hs_util_ensure_addr(0);
    if (rc == 0) {
        ble_hs_id_infer_auto(0, &s_own_addr_type);
    }
    if (s_ble_sync_sem != NULL) {
        xSemaphoreGive(s_ble_sync_sem);
    }
}

static void ble_host_task(void *param)
{
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

esp_err_t communicate_ble_advertise_once(const env_sample_t *sample, uint32_t duration_ms)
{
    if (sample == NULL || duration_ms == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    if (ret != ESP_OK) {
        return ret;
    }

    if (s_ble_sync_sem == NULL) {
        s_ble_sync_sem = xSemaphoreCreateBinary();
        if (s_ble_sync_sem == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }

    ret = nimble_port_init();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "nimble_port_init failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ble_hs_cfg.sync_cb = ble_on_sync;
    ble_svc_gap_device_name_set(CONFIG_TKADD_DEVICE_ID);
    nimble_port_freertos_init(ble_host_task);

    if (xSemaphoreTake(s_ble_sync_sem, pdMS_TO_TICKS(3000)) != pdTRUE) {
        ESP_LOGE(TAG, "BLE host sync timeout");
        nimble_port_stop();
        nimble_port_deinit();
        return ESP_ERR_TIMEOUT;
    }

    /*
     * Service Data (AD Type 0x16) for UUID 0x181A (Environmental Sensing)
     * Layout (12 bytes total = 2B UUID + 10B payload):
     *   [0..1]  UUID 0x181A (LE: 0x1A, 0x18)
     *   [2..3]  temp_c_x100 (int16 LE)
     *   [4..5]  rh_x100     (uint16 LE)
     *   [6..9]  press_pa_x10 (uint32 LE)
     *   [10..11] seq        (uint16 LE)
     */
    uint8_t svc_data[12];
    svc_data[0] = 0x1A;
    svc_data[1] = 0x18;
    memcpy(&svc_data[2], &sample->temp_c_x100, sizeof(sample->temp_c_x100));
    memcpy(&svc_data[4], &sample->rh_x100, sizeof(sample->rh_x100));
    memcpy(&svc_data[6], &sample->press_pa_x10, sizeof(sample->press_pa_x10));
    memcpy(&svc_data[10], &sample->seq, sizeof(sample->seq));

    struct ble_hs_adv_fields fields;
    memset(&fields, 0, sizeof(fields));
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.svc_data_uuid16 = svc_data;
    fields.svc_data_uuid16_len = sizeof(svc_data);

    const char *name = CONFIG_TKADD_DEVICE_ID;
    size_t name_len = strlen(name);
    if (name_len > 12) {
        name_len = 12; /* Keep total legacy ADV packet <= 31 bytes */
    }
    fields.name = (uint8_t *)name;
    fields.name_len = (uint8_t)name_len;
    fields.name_is_complete = 1;

    int rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gap_adv_set_fields failed: rc=%d", rc);
        nimble_port_stop();
        nimble_port_deinit();
        return ESP_FAIL;
    }

    struct ble_gap_adv_params adv_params;
    memset(&adv_params, 0, sizeof(adv_params));
    adv_params.conn_mode = BLE_GAP_CONN_MODE_NON;
    adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    adv_params.itvl_min = BLE_GAP_ADV_FAST_INTERVAL1_MIN;
    adv_params.itvl_max = BLE_GAP_ADV_FAST_INTERVAL1_MAX;

    rc = ble_gap_adv_start(s_own_addr_type, NULL, duration_ms, &adv_params, NULL, NULL);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gap_adv_start failed: rc=%d", rc);
        nimble_port_stop();
        nimble_port_deinit();
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "BLE ADV 0x181A started (%lu ms) | seq=%u T=%.2f RH=%.2f P=%.2f",
             (unsigned long)duration_ms,
             sample->seq,
             sample->temp_c_x100 / 100.0,
             sample->rh_x100 / 100.0,
             sample->press_pa_x10 / 1000.0);

    vTaskDelay(pdMS_TO_TICKS(duration_ms + 50));

    ble_gap_adv_stop();
    nimble_port_stop();
    nimble_port_deinit();
    ESP_LOGI(TAG, "BLE ADV stopped and radio deinitialized");
    return ESP_OK;
}
#else
esp_err_t communicate_ble_advertise_once(const env_sample_t *sample, uint32_t duration_ms)
{
    (void)sample;
    (void)duration_ms;
    ESP_LOGW(TAG, "BLE NimBLE is disabled in sdkconfig (set CONFIG_BT_ENABLED=y and CONFIG_BT_NIMBLE_ENABLED=y)");
    return ESP_ERR_NOT_SUPPORTED;
}
#endif
