#include "communicate.h"

#include <stdio.h>
#include <string.h>
#include "sdkconfig.h"
#include "esp_log.h"
#include "mqtt_client.h"
#include "nvs.h"

static const char *TAG = "tkadd_mqtt";

#define NVS_NAMESPACE       "tkadd_buf"
#define NVS_KEY_QUEUE       "pending"
#define NVS_MAX_PENDING     32

typedef struct {
    uint16_t count;
    env_sample_t items[NVS_MAX_PENDING];
} nvs_sample_queue_t;

static esp_mqtt_client_handle_t s_mqtt = NULL;
static bool s_mqtt_connected = false;

static void build_data_topic(char *buf, size_t len)
{
    snprintf(buf, len, "%s/%s/data", CONFIG_TKADD_MQTT_TOPIC_PREFIX, CONFIG_TKADD_DEVICE_ID);
}

static void build_status_topic(char *buf, size_t len)
{
    snprintf(buf, len, "%s/%s/status", CONFIG_TKADD_MQTT_TOPIC_PREFIX, CONFIG_TKADD_DEVICE_ID);
}

static void publish_sample_now(const env_sample_t *sample, const comm_derived_t *derived)
{
    if (s_mqtt == NULL || !s_mqtt_connected || sample == NULL) {
        return;
    }

    char topic[96];
    build_data_topic(topic, sizeof(topic));

    int16_t dew = derived ? derived->dew_point_c_x100 : 0;
    uint16_t ah = derived ? derived->abs_hum_x100 : 0;
    int32_t alt = derived ? derived->altitude_m_x10 : 0;
    uint8_t ev = (sample->flags & ENV_FLAG_EVENT) ? 1 : 0;
    int8_t rssi = communicate_wifi_get_rssi();

    char payload[224];
    int len = snprintf(payload, sizeof(payload),
                       "{\"id\":\"%s\",\"seq\":%u,\"t\":%.2f,\"rh\":%.2f,\"p\":%.2f,"
                       "\"dew\":%.2f,\"ah\":%.2f,\"alt\":%.1f,\"ev\":%u,\"rssi\":%d}",
                       CONFIG_TKADD_DEVICE_ID,
                       sample->seq,
                       sample->temp_c_x100 / 100.0,
                       sample->rh_x100 / 100.0,
                       sample->press_pa_x10 / 1000.0,
                       dew / 100.0,
                       ah / 100.0,
                       alt / 10.0,
                       (unsigned)ev,
                       (int)rssi);
    if (len > 0) {
        /* retain=1 so dashboard always sees the latest value even when offline */
        esp_mqtt_client_publish(s_mqtt, topic, payload, len, 1, 1);
    }
}

static void nvs_buffer_push(const env_sample_t *sample)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }

    nvs_sample_queue_t q = {0};
    size_t sz = sizeof(q);
    nvs_get_blob(h, NVS_KEY_QUEUE, &q, &sz);

    if (q.count >= NVS_MAX_PENDING) {
        memmove(&q.items[0], &q.items[1], (NVS_MAX_PENDING - 1) * sizeof(env_sample_t));
        q.count = NVS_MAX_PENDING - 1;
    }
    q.items[q.count++] = *sample;

    if (nvs_set_blob(h, NVS_KEY_QUEUE, &q, sizeof(q)) == ESP_OK) {
        nvs_commit(h);
        ESP_LOGI(TAG, "Offline: buffered sample #%u in NVS (%u pending)", sample->seq, q.count);
    }
    nvs_close(h);
}

static void nvs_buffer_flush(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }

    nvs_sample_queue_t q = {0};
    size_t sz = sizeof(q);
    if (nvs_get_blob(h, NVS_KEY_QUEUE, &q, &sz) == ESP_OK && q.count > 0) {
        ESP_LOGI(TAG, "Flushing %u buffered sample(s) from NVS to MQTT...", q.count);
        for (uint16_t i = 0; i < q.count && i < NVS_MAX_PENDING; i++) {
            publish_sample_now(&q.items[i], NULL);
        }
        nvs_erase_key(h, NVS_KEY_QUEUE);
        nvs_commit(h);
    }
    nvs_close(h);
}

static void mqtt_event_handler(void *handler_args, esp_event_base_t base,
                               int32_t event_id, void *event_data)
{
    (void)handler_args;
    (void)base;
    (void)event_data;

    switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED: {
        s_mqtt_connected = true;
        char status_topic[96];
        build_status_topic(status_topic, sizeof(status_topic));
        esp_mqtt_client_publish(s_mqtt, status_topic, "online", 0, 1, 1);
        ESP_LOGI(TAG, "MQTT connected to %s", CONFIG_TKADD_MQTT_BROKER_URI);
        nvs_buffer_flush();
        break;
    }
    case MQTT_EVENT_DISCONNECTED:
        s_mqtt_connected = false;
        ESP_LOGW(TAG, "MQTT disconnected (will buffer samples in NVS)");
        break;
    default:
        break;
    }
}

esp_err_t communicate_mqtt_start(void)
{
#ifndef CONFIG_TKADD_MQTT_ENABLE
    return ESP_OK;
#else
    if (s_mqtt != NULL) {
        return ESP_OK;
    }
    if (strlen(CONFIG_TKADD_MQTT_BROKER_URI) == 0) {
        ESP_LOGW(TAG, "MQTT enabled but broker URI is empty");
        return ESP_ERR_INVALID_ARG;
    }

    static char s_lwt_topic[96];
    build_status_topic(s_lwt_topic, sizeof(s_lwt_topic));

    esp_mqtt_client_config_t cfg = {
        .broker.address.uri = CONFIG_TKADD_MQTT_BROKER_URI,
        .session.last_will = {
            .topic = s_lwt_topic,
            .msg = "offline",
            .qos = 1,
            .retain = 1,
        },
    };

    s_mqtt = esp_mqtt_client_init(&cfg);
    if (s_mqtt == NULL) {
        return ESP_ERR_NO_MEM;
    }
    esp_mqtt_client_register_event(s_mqtt, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);
    esp_err_t ret = esp_mqtt_client_start(s_mqtt);
    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "MQTT client started -> %s", CONFIG_TKADD_MQTT_BROKER_URI);
    }
    return ret;
#endif
}

esp_err_t communicate_mqtt_publish(const env_sample_t *sample, const comm_derived_t *derived)
{
#ifndef CONFIG_TKADD_MQTT_ENABLE
    (void)sample;
    (void)derived;
    return ESP_OK;
#else
    if (sample == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_mqtt != NULL && s_mqtt_connected) {
        publish_sample_now(sample, derived);
    } else {
        nvs_buffer_push(sample);
    }
    return ESP_OK;
#endif
}

void communicate_mqtt_stop(void)
{
    if (s_mqtt != NULL) {
        esp_mqtt_client_stop(s_mqtt);
        esp_mqtt_client_destroy(s_mqtt);
        s_mqtt = NULL;
        s_mqtt_connected = false;
    }
}
