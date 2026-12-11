#include "communicate.h"

#include <stdio.h>
#include <string.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "nvs_flash.h"

static const char *TAG = "tkadd_comm";

#ifndef CONFIG_TKADD_WEB_HISTORY_LEN
#define CONFIG_TKADD_WEB_HISTORY_LEN 60
#endif

typedef struct {
    uint16_t seq;
    int16_t  temp_c_x100;
    uint16_t rh_x100;
    uint32_t press_pa_x10;
} hist_point_t;

static SemaphoreHandle_t s_data_mutex = NULL;
static env_sample_t s_latest_sample = {0};
static comm_derived_t s_latest_derived = {0};
static bool s_has_sample = false;

static hist_point_t s_history[CONFIG_TKADD_WEB_HISTORY_LEN];
static size_t s_hist_head = 0;
static size_t s_hist_count = 0;

static bool s_wifi_initialized = false;
static bool s_wifi_connected = false;
static char s_ip_str[16] = "";
static httpd_handle_t s_httpd = NULL;
static esp_event_handler_instance_t s_wifi_event_inst = NULL;
static esp_event_handler_instance_t s_ip_event_inst = NULL;

/* Embedded lightweight dashboard (no external CDN required) */
static const char INDEX_HTML[] =
"<!DOCTYPE html><html lang=\"vi\"><head><meta charset=\"UTF-8\">"
"<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
"<title>TKADD Weather Node</title><style>"
"body{font-family:system-ui,-apple-system,sans-serif;background:#0f172a;color:#e2e8f0;margin:0;padding:16px}"
"h1{margin:0 0 4px;font-size:1.35rem;color:#38bdf8}.sub{color:#94a3b8;font-size:.85rem;margin-bottom:16px}"
".grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(145px,1fr));gap:10px;margin-bottom:16px}"
".card{background:#1e293b;border-radius:10px;padding:12px;border:1px solid #334155}"
".lbl{font-size:.75rem;color:#94a3b8;text-transform:uppercase}.val{font-size:1.5rem;font-weight:700;margin-top:4px}"
".unit{font-size:.85rem;color:#94a3b8;font-weight:400}"
".badge{display:inline-block;padding:2px 8px;border-radius:999px;font-size:.75rem;font-weight:600}"
".ok{background:#064e3b;color:#34d399}.warn{background:#7f1d1d;color:#fca5a5}"
"canvas{width:100%;height:190px;background:#1e293b;border-radius:10px;border:1px solid #334155;display:block}"
"</style></head><body>"
"<h1>TKADD Environmental Node</h1>"
"<div class=\"sub\">ID: <b id=\"id\">--</b> | Seq: <b id=\"seq\">0</b> | RSSI: <b id=\"rssi\">--</b> dBm | "
"<span id=\"ev\" class=\"badge ok\">NORMAL</span></div>"
"<div class=\"grid\">"
"<div class=\"card\"><div class=\"lbl\">Nhiet do</div><div class=\"val\"><span id=\"t\">--</span><span class=\"unit\"> °C</span></div></div>"
"<div class=\"card\"><div class=\"lbl\">Do am</div><div class=\"val\"><span id=\"rh\">--</span><span class=\"unit\"> %RH</span></div></div>"
"<div class=\"card\"><div class=\"lbl\">Ap suat</div><div class=\"val\"><span id=\"p\">--</span><span class=\"unit\"> hPa</span></div></div>"
"<div class=\"card\"><div class=\"lbl\">Diem suong</div><div class=\"val\"><span id=\"dew\">--</span><span class=\"unit\"> °C</span></div></div>"
"<div class=\"card\"><div class=\"lbl\">Do am tuyet doi</div><div class=\"val\"><span id=\"ah\">--</span><span class=\"unit\"> g/m³</span></div></div>"
"<div class=\"card\"><div class=\"lbl\">Do cao / Xu huong</div><div class=\"val\"><span id=\"alt\">--</span><span class=\"unit\"> m</span> <span id=\"tr\" style=\"font-size:1rem\">→</span></div></div>"
"</div>"
"<div class=\"lbl\" style=\"margin-bottom:6px\">Bieu do nhiet do (xanh) & do am (tim)</div>"
"<canvas id=\"chart\" width=\"640\" height=\"190\"></canvas>"
"<script>"
"function draw(h){const c=document.getElementById('chart'),ctx=c.getContext('2d');"
"ctx.clearRect(0,0,c.width,c.height);if(!h||h.length<2)return;"
"const plot=(arr,col)=>{let mn=Math.min(...arr),mx=Math.max(...arr);if(mx-mn<0.1){mn-=0.5;mx+=0.5;}"
"ctx.strokeStyle=col;ctx.lineWidth=2;ctx.beginPath();"
"arr.forEach((v,i)=>{const x=12+(i/(arr.length-1))*(c.width-24),y=c.height-14-((v-mn)/(mx-mn))*(c.height-28);"
"i?ctx.lineTo(x,y):ctx.moveTo(x,y);});ctx.stroke();};"
"plot(h.map(x=>x.t),'#38bdf8');plot(h.map(x=>x.rh),'#c084fc');}"
"async function poll(){try{const r=await fetch('/api/data');const d=await r.json();"
"document.getElementById('id').textContent=d.id;"
"document.getElementById('seq').textContent=d.seq;"
"document.getElementById('rssi').textContent=d.rssi;"
"document.getElementById('t').textContent=d.t.toFixed(2);"
"document.getElementById('rh').textContent=d.rh.toFixed(2);"
"document.getElementById('p').textContent=d.p.toFixed(2);"
"document.getElementById('dew').textContent=d.dew.toFixed(2);"
"document.getElementById('ah').textContent=d.ah.toFixed(2);"
"document.getElementById('alt').textContent=d.alt.toFixed(1);"
"document.getElementById('tr').textContent=d.trend>0?'↑':(d.trend<0?'↓':'→');"
"const ev=document.getElementById('ev');ev.textContent=d.ev?'EVENT':'NORMAL';ev.className='badge '+(d.ev?'warn':'ok');"
"draw(d.history);}catch(e){}}"
"poll();setInterval(poll,2000);"
"</script></body></html>";

static void wifi_event_handler(void *arg, esp_event_base_t event_base,
                               int32_t event_id, void *event_data)
{
    (void)arg;
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        ESP_LOGI(TAG, "Wi-Fi STA started, connecting to \"%s\"...", CONFIG_TKADD_WIFI_SSID);
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        s_wifi_connected = false;
        s_ip_str[0] = '\0';
        ESP_LOGW(TAG, "Wi-Fi disconnected, retrying...");
        esp_wifi_connect();
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        s_wifi_connected = true;
        snprintf(s_ip_str, sizeof(s_ip_str), IPSTR, IP2STR(&event->ip_info.ip));
        int8_t rssi = communicate_wifi_get_rssi();
        ESP_LOGI(TAG, "Wi-Fi connected | IP=" IPSTR " | RSSI=%d dBm | URL=http://" IPSTR "/",
                 IP2STR(&event->ip_info.ip), rssi, IP2STR(&event->ip_info.ip));
    }
}

static esp_err_t handle_root_get(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, INDEX_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t handle_api_data_get(httpd_req_t *req)
{
    env_sample_t sample = {0};
    comm_derived_t derived = {0};
    hist_point_t hist_copy[CONFIG_TKADD_WEB_HISTORY_LEN];
    size_t hist_count = 0;

    if (s_data_mutex && xSemaphoreTake(s_data_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        sample = s_latest_sample;
        derived = s_latest_derived;
        hist_count = s_hist_count;
        size_t start = (s_hist_head + CONFIG_TKADD_WEB_HISTORY_LEN - s_hist_count) % CONFIG_TKADD_WEB_HISTORY_LEN;
        for (size_t i = 0; i < hist_count; i++) {
            hist_copy[i] = s_history[(start + i) % CONFIG_TKADD_WEB_HISTORY_LEN];
        }
        xSemaphoreGive(s_data_mutex);
    }

    int8_t rssi = communicate_wifi_get_rssi();
    uint8_t ev = (sample.flags & ENV_FLAG_EVENT) ? 1 : 0;

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");

    char buf[256];
    int len = snprintf(buf, sizeof(buf),
                       "{\"id\":\"%s\",\"seq\":%u,\"t\":%.2f,\"rh\":%.2f,\"p\":%.2f,"
                       "\"dew\":%.2f,\"ah\":%.2f,\"alt\":%.1f,\"trend\":%d,\"ev\":%u,\"rssi\":%d,\"history\":[",
                       CONFIG_TKADD_DEVICE_ID,
                       sample.seq,
                       sample.temp_c_x100 / 100.0,
                       sample.rh_x100 / 100.0,
                       sample.press_pa_x10 / 1000.0,
                       derived.dew_point_c_x100 / 100.0,
                       derived.abs_hum_x100 / 100.0,
                       derived.altitude_m_x10 / 10.0,
                       (int)derived.press_trend,
                       (unsigned)ev,
                       (int)rssi);
    if (len < 0 || httpd_resp_send_chunk(req, buf, len) != ESP_OK) {
        return ESP_FAIL;
    }

    for (size_t i = 0; i < hist_count; i++) {
        len = snprintf(buf, sizeof(buf), "%s{\"s\":%u,\"t\":%.2f,\"rh\":%.2f,\"p\":%.2f}",
                       (i == 0) ? "" : ",",
                       hist_copy[i].seq,
                       hist_copy[i].temp_c_x100 / 100.0,
                       hist_copy[i].rh_x100 / 100.0,
                       hist_copy[i].press_pa_x10 / 1000.0);
        if (len < 0 || httpd_resp_send_chunk(req, buf, len) != ESP_OK) {
            return ESP_FAIL;
        }
    }

    if (httpd_resp_send_chunk(req, "]}", 2) != ESP_OK) {
        return ESP_FAIL;
    }
    return httpd_resp_send_chunk(req, NULL, 0);
}

static esp_err_t start_webserver(void)
{
    if (s_httpd != NULL) {
        return ESP_OK;
    }
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.lru_purge_enable = true;

    esp_err_t err = httpd_start(&s_httpd, &config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start HTTP server: %s", esp_err_to_name(err));
        return err;
    }

    const httpd_uri_t root_uri = {
        .uri = "/",
        .method = HTTP_GET,
        .handler = handle_root_get,
        .user_ctx = NULL,
    };
    const httpd_uri_t api_uri = {
        .uri = "/api/data",
        .method = HTTP_GET,
        .handler = handle_api_data_get,
        .user_ctx = NULL,
    };

    httpd_register_uri_handler(s_httpd, &root_uri);
    httpd_register_uri_handler(s_httpd, &api_uri);
    ESP_LOGI(TAG, "HTTP WebServer started on port %d", config.server_port);
    return ESP_OK;
}

esp_err_t communicate_init(void)
{
    if (s_data_mutex == NULL) {
        s_data_mutex = xSemaphoreCreateMutex();
        if (s_data_mutex == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }

    if (s_wifi_initialized) {
        return ESP_OK;
    }

    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    if (ret != ESP_OK) {
        return ret;
    }

    ret = esp_netif_init();
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
        return ret;
    }

    ret = esp_event_loop_create_default();
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
        return ret;
    }

    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ret = esp_wifi_init(&cfg);
    if (ret != ESP_OK) {
        return ret;
    }

    ret = esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                              &wifi_event_handler, NULL, &s_wifi_event_inst);
    if (ret != ESP_OK) {
        return ret;
    }

    ret = esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                              &wifi_event_handler, NULL, &s_ip_event_inst);
    if (ret != ESP_OK) {
        return ret;
    }

    s_wifi_initialized = true;
    return ESP_OK;
}

esp_err_t communicate_start(void)
{
    if (!s_wifi_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    if (strlen(CONFIG_TKADD_WIFI_SSID) == 0) {
        ESP_LOGW(TAG, "Wi-Fi SSID is empty! Set CONFIG_TKADD_WIFI_SSID via menuconfig or sdkconfig.defaults.local");
    }

    wifi_config_t wifi_cfg = {0};
    strncpy((char *)wifi_cfg.sta.ssid, CONFIG_TKADD_WIFI_SSID, sizeof(wifi_cfg.sta.ssid) - 1);
    strncpy((char *)wifi_cfg.sta.password, CONFIG_TKADD_WIFI_PASSWORD, sizeof(wifi_cfg.sta.password) - 1);
    wifi_cfg.sta.threshold.authmode = (strlen(CONFIG_TKADD_WIFI_PASSWORD) > 0)
                                          ? WIFI_AUTH_WPA2_PSK
                                          : WIFI_AUTH_OPEN;

    esp_err_t ret = esp_wifi_set_mode(WIFI_MODE_STA);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = esp_wifi_start();
    if (ret != ESP_OK) {
        return ret;
    }

    return start_webserver();
}

esp_err_t communicate_update_sample(const env_sample_t *sample, const comm_derived_t *derived)
{
    if (sample == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_data_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    if (xSemaphoreTake(s_data_mutex, pdMS_TO_TICKS(100)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }

    s_latest_sample = *sample;
    if (derived != NULL) {
        s_latest_derived = *derived;
    } else {
        memset(&s_latest_derived, 0, sizeof(s_latest_derived));
    }
    s_has_sample = true;

    s_history[s_hist_head].seq = sample->seq;
    s_history[s_hist_head].temp_c_x100 = sample->temp_c_x100;
    s_history[s_hist_head].rh_x100 = sample->rh_x100;
    s_history[s_hist_head].press_pa_x10 = sample->press_pa_x10;
    s_hist_head = (s_hist_head + 1) % CONFIG_TKADD_WEB_HISTORY_LEN;
    if (s_hist_count < CONFIG_TKADD_WEB_HISTORY_LEN) {
        s_hist_count++;
    }

    xSemaphoreGive(s_data_mutex);
    return ESP_OK;
}

bool communicate_wifi_is_connected(void)
{
    return s_wifi_connected;
}

int8_t communicate_wifi_get_rssi(void)
{
    if (!s_wifi_connected) {
        return 0;
    }
    wifi_ap_record_t ap_info = {0};
    if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK) {
        return ap_info.rssi;
    }
    return 0;
}

const char *communicate_wifi_get_ip(void)
{
    return s_ip_str;
}

esp_err_t communicate_deinit(void)
{
    if (s_httpd != NULL) {
        httpd_stop(s_httpd);
        s_httpd = NULL;
    }
    if (s_wifi_initialized) {
        esp_wifi_stop();
        esp_wifi_deinit();
        if (s_wifi_event_inst) {
            esp_event_handler_instance_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, s_wifi_event_inst);
            s_wifi_event_inst = NULL;
        }
        if (s_ip_event_inst) {
            esp_event_handler_instance_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP, s_ip_event_inst);
            s_ip_event_inst = NULL;
        }
        s_wifi_initialized = false;
        s_wifi_connected = false;
    }
    return ESP_OK;
}
