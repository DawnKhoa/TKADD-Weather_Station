#include "communicate.h"

#include <stdio.h>
#include <string.h>

#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "mqtt_client.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "tkadd_mqtt";

#define MQTT_BUF_NAMESPACE  "tkadd_buf"
#define MQTT_BUF_KEY        "queue"
#define MQTT_BUF_CAPACITY   64U

#define WIFI_CONNECTED_BIT  BIT0
#define WIFI_FAIL_BIT       BIT1
#define MQTT_CONNECTED_BIT  BIT2
#define MQTT_ERROR_BIT      BIT3

typedef struct {
    env_sample_t sample;
    int16_t      dew_point_c_x100;
} mqtt_buf_item_t;

typedef struct {
    uint16_t        head;
    uint16_t        count;
    mqtt_buf_item_t items[MQTT_BUF_CAPACITY];
} mqtt_buf_store_t;

static esp_mqtt_client_handle_t s_demo_mqtt_client = NULL;
static bool s_demo_mqtt_connected = false;

static esp_err_t ensure_nvs_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    return err;
}

static esp_err_t buf_load(mqtt_buf_store_t *store)
{
    memset(store, 0, sizeof(*store));
    esp_err_t err = ensure_nvs_init();
    if (err != ESP_OK) {
        return err;
    }

    nvs_handle_t h;
    err = nvs_open(MQTT_BUF_NAMESPACE, NVS_READONLY, &h);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        return ESP_OK;
    }
    if (err != ESP_OK) {
        return err;
    }

    size_t len = sizeof(*store);
    err = nvs_get_blob(h, MQTT_BUF_KEY, store, &len);
    nvs_close(h);

    if (err == ESP_ERR_NVS_NOT_FOUND || len != sizeof(*store)) {
        memset(store, 0, sizeof(*store));
        return ESP_OK;
    }
    if (store->head >= MQTT_BUF_CAPACITY || store->count > MQTT_BUF_CAPACITY) {
        memset(store, 0, sizeof(*store));
    }
    return err;
}

static esp_err_t buf_save(const mqtt_buf_store_t *store)
{
    esp_err_t err = ensure_nvs_init();
    if (err != ESP_OK) {
        return err;
    }

    nvs_handle_t h;
    err = nvs_open(MQTT_BUF_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }

    err = nvs_set_blob(h, MQTT_BUF_KEY, store, sizeof(*store));
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

esp_err_t communicate_buffer_push(const env_sample_t *sample, const comm_derived_t *derived)
{
    if (sample == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    mqtt_buf_store_t *store = calloc(1, sizeof(*store));
    if (store == NULL) {
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = buf_load(store);
    if (err == ESP_OK) {
        uint16_t tail = (uint16_t)((store->head + store->count) % MQTT_BUF_CAPACITY);
        store->items[tail].sample = *sample;
        store->items[tail].dew_point_c_x100 = (derived != NULL) ? derived->dew_point_c_x100 : 0;

        if (store->count < MQTT_BUF_CAPACITY) {
            store->count++;
        } else {
            /* Overwrite oldest sample when full */
            store->head = (uint16_t)((store->head + 1U) % MQTT_BUF_CAPACITY);
        }
        err = buf_save(store);
        ESP_LOGI(TAG, "Buffered sample #%u in NVS (queued=%u/%u)",
                 sample->seq, store->count, (unsigned)MQTT_BUF_CAPACITY);
    }

    free(store);
    return err;
}

size_t communicate_buffer_count(void)
{
    mqtt_buf_store_t *store = calloc(1, sizeof(*store));
    if (store == NULL) {
        return 0;
    }
    size_t count = 0;
    if (buf_load(store) == ESP_OK) {
        count = store->count;
    }
    free(store);
    return count;
}

static int format_sample_json(char *buf, size_t buf_sz,
                              const env_sample_t *s, int16_t dew_x100, int8_t rssi)
{
    return snprintf(buf, buf_sz,
                    "{\"id\":\"%s\",\"seq\":%u,\"t\":%.2f,\"rh\":%.2f,"
                    "\"p\":%.2f,\"dew\":%.2f,\"ev\":%u,\"rssi\":%d,\"t_rel\":%lu}",
                    CONFIG_TKADD_DEVICE_ID,
                    (unsigned)s->seq,
                    s->temp_c_x100 / 100.0,
                    s->rh_x100 / 100.0,
                    s->press_pa_x10 / 1000.0,
                    dew_x100 / 100.0,
                    (unsigned)s->flags,
                    (int)rssi,
                    (unsigned long)s->t_rel_s);
}

/* ---- One-shot Wi-Fi + MQTT flush for LOGGER mode ---- */

typedef struct {
    EventGroupHandle_t eg;
    int retry_count;
} flush_ctx_t;

static void flush_wifi_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    flush_ctx_t *ctx = (flush_ctx_t *)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        if (ctx->retry_count < 3) {
            ctx->retry_count++;
            esp_wifi_connect();
        } else {
            xEventGroupSetBits(ctx->eg, WIFI_FAIL_BIT);
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        xEventGroupSetBits(ctx->eg, WIFI_CONNECTED_BIT);
    }
}

static void flush_mqtt_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)base;
    (void)data;
    flush_ctx_t *ctx = (flush_ctx_t *)arg;
    if (id == MQTT_EVENT_CONNECTED) {
        xEventGroupSetBits(ctx->eg, MQTT_CONNECTED_BIT);
    } else if (id == MQTT_EVENT_ERROR) {
        xEventGroupSetBits(ctx->eg, MQTT_ERROR_BIT);
    }
}

esp_err_t communicate_mqtt_flush_once(uint32_t timeout_ms)
{
    if (strlen(CONFIG_TKADD_MQTT_BROKER_URI) == 0 || strlen(CONFIG_TKADD_WIFI_SSID) == 0) {
        ESP_LOGW(TAG, "MQTT broker URI or Wi-Fi SSID not configured; keeping samples in NVS");
        return ESP_ERR_INVALID_STATE;
    }

    mqtt_buf_store_t *store = calloc(1, sizeof(*store));
    if (store == NULL) {
        return ESP_ERR_NO_MEM;
    }
    if (buf_load(store) != ESP_OK || store->count == 0) {
        free(store);
        return ESP_OK;
    }

    esp_err_t err = ensure_nvs_init();
    if (err != ESP_OK) {
        free(store);
        return err;
    }

    flush_ctx_t ctx = {
        .eg = xEventGroupCreate(),
        .retry_count = 0,
    };
    if (ctx.eg == NULL) {
        free(store);
        return ESP_ERR_NO_MEM;
    }

    /* Init TCP/IP + Wi-Fi STA */
    esp_netif_init();
    esp_event_loop_create_default();
    esp_netif_t *sta_netif = esp_netif_create_default_wifi_sta();

    wifi_init_config_t wcfg = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&wcfg);
    if (err != ESP_OK) {
        goto cleanup_eg;
    }

    esp_event_handler_instance_t h_wifi = NULL, h_ip = NULL;
    esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &flush_wifi_handler, &ctx, &h_wifi);
    esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &flush_wifi_handler, &ctx, &h_ip);

    wifi_config_t wifi_cfg = {0};
    strncpy((char *)wifi_cfg.sta.ssid, CONFIG_TKADD_WIFI_SSID, sizeof(wifi_cfg.sta.ssid) - 1);
    strncpy((char *)wifi_cfg.sta.password, CONFIG_TKADD_WIFI_PASSWORD, sizeof(wifi_cfg.sta.password) - 1);
    wifi_cfg.sta.threshold.authmode = (strlen(CONFIG_TKADD_WIFI_PASSWORD) > 0)
                                          ? WIFI_AUTH_WPA2_PSK
                                          : WIFI_AUTH_OPEN;

    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg);
    esp_wifi_start();

    EventBits_t bits = xEventGroupWaitBits(ctx.eg, WIFI_CONNECTED_BIT | WIFI_FAIL_BIT,
                                           pdFALSE, pdFALSE, pdMS_TO_TICKS(timeout_ms));
    if (!(bits & WIFI_CONNECTED_BIT)) {
        ESP_LOGW(TAG, "Wi-Fi connect timeout/failed; %u samples remain in NVS", store->count);
        err = ESP_ERR_TIMEOUT;
        goto cleanup_wifi;
    }

    wifi_ap_record_t ap_info = {0};
    int8_t rssi = (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK) ? ap_info.rssi : 0;

    /* Connect MQTT client */
    esp_mqtt_client_config_t mcfg = {
        .broker.address.uri = CONFIG_TKADD_MQTT_BROKER_URI,
        .credentials.client_id = CONFIG_TKADD_DEVICE_ID,
    };
    if (strlen(CONFIG_TKADD_MQTT_USERNAME) > 0) {
        mcfg.credentials.username = CONFIG_TKADD_MQTT_USERNAME;
        mcfg.credentials.authentication.password = CONFIG_TKADD_MQTT_PASSWORD;
    }

    esp_mqtt_client_handle_t client = esp_mqtt_client_init(&mcfg);
    if (client == NULL) {
        err = ESP_FAIL;
        goto cleanup_wifi;
    }
    esp_mqtt_client_register_event(client, ESP_EVENT_ANY_ID, &flush_mqtt_handler, &ctx);
    esp_mqtt_client_start(client);

    bits = xEventGroupWaitBits(ctx.eg, MQTT_CONNECTED_BIT | MQTT_ERROR_BIT,
                               pdFALSE, pdFALSE, pdMS_TO_TICKS(timeout_ms));
    if (!(bits & MQTT_CONNECTED_BIT)) {
        ESP_LOGW(TAG, "MQTT connect timeout/failed; %u samples remain in NVS", store->count);
        err = ESP_ERR_TIMEOUT;
        goto cleanup_mqtt;
    }

    char topic_data[96];
    char topic_status[96];
    snprintf(topic_data, sizeof(topic_data), "%s/%s/data",
             CONFIG_TKADD_MQTT_TOPIC_PREFIX, CONFIG_TKADD_DEVICE_ID);
    snprintf(topic_status, sizeof(topic_status), "%s/%s/status",
             CONFIG_TKADD_MQTT_TOPIC_PREFIX, CONFIG_TKADD_DEVICE_ID);

    char payload[256];
    uint16_t sent = 0;
    while (store->count > 0) {
        const mqtt_buf_item_t *it = &store->items[store->head];
        format_sample_json(payload, sizeof(payload), &it->sample, it->dew_point_c_x100, rssi);
        int retain = (store->count == 1) ? 1 : 0; /* Retain latest sample for dashboard */
        int msg_id = esp_mqtt_client_publish(client, topic_data, payload, 0, 1, retain);
        if (msg_id < 0) {
            ESP_LOGW(TAG, "MQTT publish failed at seq=%u", it->sample.seq);
            break;
        }
        store->head = (uint16_t)((store->head + 1U) % MQTT_BUF_CAPACITY);
        store->count--;
        sent++;
    }

    if (sent > 0) {
        char status_msg[96];
        snprintf(status_msg, sizeof(status_msg),
                 "{\"id\":\"%s\",\"sent\":%u,\"queued\":%u,\"rssi\":%d}",
                 CONFIG_TKADD_DEVICE_ID, sent, store->count, (int)rssi);
        esp_mqtt_client_publish(client, topic_status, status_msg, 0, 0, 1);
        vTaskDelay(pdMS_TO_TICKS(150)); /* Brief flush window for TCP outbox */
        buf_save(store);
        ESP_LOGI(TAG, "MQTT flushed %u samples to %s (remaining=%u)", sent, topic_data, store->count);
        err = ESP_OK;
    }

cleanup_mqtt:
    esp_mqtt_client_stop(client);
    esp_mqtt_client_destroy(client);

cleanup_wifi:
    if (h_wifi) {
        esp_event_handler_instance_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, h_wifi);
    }
    if (h_ip) {
        esp_event_handler_instance_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP, h_ip);
    }
    esp_wifi_stop();
    esp_wifi_deinit();
    if (sta_netif) {
        esp_netif_destroy_default_wifi(sta_netif);
    }

cleanup_eg:
    vEventGroupDelete(ctx.eg);
    free(store);
    return err;
}

/* ---- Persistent MQTT publish for DEMO mode ---- */

static void demo_mqtt_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)base;
    (void)data;
    if (id == MQTT_EVENT_CONNECTED) {
        s_demo_mqtt_connected = true;
        ESP_LOGI(TAG, "DEMO MQTT connected to %s", CONFIG_TKADD_MQTT_BROKER_URI);
    } else if (id == MQTT_EVENT_DISCONNECTED) {
        s_demo_mqtt_connected = false;
    }
}

esp_err_t communicate_mqtt_publish_demo(const env_sample_t *sample, const comm_derived_t *derived)
{
    if (sample == NULL || strlen(CONFIG_TKADD_MQTT_BROKER_URI) == 0 || !communicate_wifi_is_connected()) {
        return ESP_OK;
    }

    if (s_demo_mqtt_client == NULL) {
        esp_mqtt_client_config_t mcfg = {
            .broker.address.uri = CONFIG_TKADD_MQTT_BROKER_URI,
            .credentials.client_id = CONFIG_TKADD_DEVICE_ID,
        };
        if (strlen(CONFIG_TKADD_MQTT_USERNAME) > 0) {
            mcfg.credentials.username = CONFIG_TKADD_MQTT_USERNAME;
            mcfg.credentials.authentication.password = CONFIG_TKADD_MQTT_PASSWORD;
        }
        s_demo_mqtt_client = esp_mqtt_client_init(&mcfg);
        if (s_demo_mqtt_client == NULL) {
            return ESP_FAIL;
        }
        esp_mqtt_client_register_event(s_demo_mqtt_client, ESP_EVENT_ANY_ID, &demo_mqtt_handler, NULL);
        esp_mqtt_client_start(s_demo_mqtt_client);
        return ESP_OK;
    }

    if (!s_demo_mqtt_connected) {
        return ESP_ERR_INVALID_STATE;
    }

    char topic[96];
    char payload[256];
    snprintf(topic, sizeof(topic), "%s/%s/data",
             CONFIG_TKADD_MQTT_TOPIC_PREFIX, CONFIG_TKADD_DEVICE_ID);
    format_sample_json(payload, sizeof(payload), sample,
                       (derived != NULL) ? derived->dew_point_c_x100 : 0,
                       communicate_wifi_get_rssi());
    int msg_id = esp_mqtt_client_publish(s_demo_mqtt_client, topic, payload, 0, 0, 1);
    return (msg_id >= 0) ? ESP_OK : ESP_FAIL;
}
