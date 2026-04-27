#include "moss_network.h"
#include "moss_config.h"
#include "moss_fan.h"
#include "moss_sdcard.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_http_server.h"
#include "cJSON.h"
#include "driver/gpio.h"
#include <string.h>

static bool network_base_initialized = false;
static bool is_ap_on = false;
static httpd_handle_t server = NULL;

// ── CORS 响应头（所有接口都加）────────────────────────
static void set_cors_headers(httpd_req_t *req) {
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin",  "*");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Methods", "GET, POST, OPTIONS");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Headers", "Content-Type");
}

// ── GET /api/status ──────────────────────────────────
static esp_err_t api_sync_data_handler(httpd_req_t *req) {
    set_cors_headers(req);
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "code", 200);
    cJSON_AddStringToObject(root, "msg", "sync success");

    // 8 个舱室数据
    cJSON *data_array = cJSON_CreateArray();
    for (int i = 0; i < 8; i++) {
        cJSON *g = cJSON_CreateObject();
        cJSON_AddNumberToObject(g, "group",          i + 1);
        cJSON_AddNumberToObject(g, "temp",           moss_groups[i].current_temp);
        cJSON_AddNumberToObject(g, "hum",            moss_groups[i].current_hum);
        cJSON_AddNumberToObject(g, "day",            moss_groups[i].experiment_day);
        cJSON_AddNumberToObject(g, "max_temp",       moss_groups[i].day_max_temp);
        cJSON_AddNumberToObject(g, "min_temp",       moss_groups[i].day_min_temp);
        cJSON_AddBoolToObject  (g, "fan_on",         moss_groups[i].is_fan_on);
        cJSON_AddBoolToObject  (g, "light_on",       moss_groups[i].is_light_on);
        cJSON_AddBoolToObject  (g, "manual",         moss_groups[i].manual_override);
        // 调度参数
        cJSON_AddNumberToObject(g, "fan_times",      moss_groups[i].times_per_day);
        cJSON_AddNumberToObject(g, "fan_duration",   moss_groups[i].duration_sec);
        cJSON_AddNumberToObject(g, "light_times",    moss_groups[i].light_times_per_day);
        cJSON_AddNumberToObject(g, "light_duration", moss_groups[i].light_duration_sec);
        // 告警阈值
        cJSON_AddNumberToObject(g, "temp_min",       moss_groups[i].temp_alert_min);
        cJSON_AddNumberToObject(g, "temp_max",       moss_groups[i].temp_alert_max);
        cJSON_AddNumberToObject(g, "hum_min",        moss_groups[i].hum_alert_min);
        cJSON_AddNumberToObject(g, "hum_max",        moss_groups[i].hum_alert_max);
        // 温度历史曲线
        cJSON *hist = cJSON_CreateFloatArray(moss_groups[i].temp_history, moss_groups[i].history_count);
        cJSON_AddItemToObject(g, "history_temp", hist);
        cJSON_AddItemToArray(data_array, g);
    }
    cJSON_AddItemToObject(root, "data", data_array);

    // 水泵状态 + 调度参数
    cJSON_AddBoolToObject  (root, "pump_on",       moss_groups[8].is_light_on);
    cJSON_AddNumberToObject(root, "pump_times",    moss_groups[8].times_per_day);
    cJSON_AddNumberToObject(root, "pump_duration", moss_groups[8].duration_sec);

    // 最近 N 条事件日志（从最新到最旧）
    int n = moss_event_count < 30 ? moss_event_count : 30;
    cJSON *events = cJSON_CreateArray();
    for (int k = 0; k < n; k++) {
        int idx = ((moss_event_head - 1 - k) + MOSS_EVENT_LOG_SIZE) % MOSS_EVENT_LOG_SIZE;
        cJSON *ev = cJSON_CreateObject();
        cJSON_AddNumberToObject(ev, "group", moss_event_log[idx].group);
        cJSON_AddNumberToObject(ev, "type",  moss_event_log[idx].type);
        cJSON_AddNumberToObject(ev, "time",  (double)moss_event_log[idx].time_sec);
        cJSON_AddNumberToObject(ev, "value", moss_event_log[idx].value);
        cJSON_AddItemToArray(events, ev);
    }
    cJSON_AddItemToObject(root, "events", events);

    char *json_str = cJSON_PrintUnformatted(root);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json_str, HTTPD_RESP_USE_STRLEN);
    free(json_str);
    cJSON_Delete(root);
    ESP_LOGI("NETWORK", "已向小程序下发全量同步数据!");
    return ESP_OK;
}
static const httpd_uri_t route_sync_data = {
    .uri = "/api/status", .method = HTTP_GET, .handler = api_sync_data_handler, .user_ctx = NULL
};

// ── POST /api/control ────────────────────────────────
static esp_err_t api_control_handler(httpd_req_t *req) {
    set_cors_headers(req);
    char buf[256];
    int len = req->content_len;
    if (len <= 0 || len >= (int)sizeof(buf)) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid body"); return ESP_FAIL; }
    if (httpd_req_recv(req, buf, len) <= 0)   { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Recv failed");  return ESP_FAIL; }
    buf[len] = '\0';
    cJSON *body = cJSON_Parse(buf);
    if (!body) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON"); return ESP_FAIL; }

    cJSON *j_group  = cJSON_GetObjectItem(body, "group");
    cJSON *j_fan    = cJSON_GetObjectItem(body, "fan");
    cJSON *j_light  = cJSON_GetObjectItem(body, "light");
    cJSON *j_manual = cJSON_GetObjectItem(body, "manual");

    if (!j_group || !cJSON_IsNumber(j_group)) { cJSON_Delete(body); httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing group"); return ESP_FAIL; }
    int idx = (int)cJSON_GetNumberValue(j_group) - 1;
    if (idx < 0 || idx > 7) { cJSON_Delete(body); httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Group out of range"); return ESP_FAIL; }

    if (j_manual && cJSON_IsBool(j_manual)) moss_groups[idx].manual_override = cJSON_IsTrue(j_manual);
    if (j_fan    && cJSON_IsBool(j_fan)) {
        bool on = cJSON_IsTrue(j_fan);
        int pin = moss_groups[idx].fan_pin;
        if (pin >= 0) gpio_set_level(pin, on ? 0 : 1);
        moss_groups[idx].is_fan_on = on;
    }
    if (j_light  && cJSON_IsBool(j_light)) {
        bool on = cJSON_IsTrue(j_light);
        int pin = moss_groups[idx].light_pin;
        if (pin > 0) gpio_set_level(pin, on ? 1 : 0);
        moss_groups[idx].is_light_on = on;
    }
    cJSON_Delete(body);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, "{\"code\":200,\"msg\":\"ok\"}", HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}
static const httpd_uri_t route_control = {
    .uri = "/api/control", .method = HTTP_POST, .handler = api_control_handler, .user_ctx = NULL
};

// ── POST /api/pump ───────────────────────────────────
static esp_err_t api_pump_handler(httpd_req_t *req) {
    set_cors_headers(req);
    char buf[64];
    int len = req->content_len;
    if (len <= 0 || len >= (int)sizeof(buf)) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid body"); return ESP_FAIL; }
    if (httpd_req_recv(req, buf, len) <= 0)   { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Recv failed");  return ESP_FAIL; }
    buf[len] = '\0';
    cJSON *body = cJSON_Parse(buf);
    if (!body) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON"); return ESP_FAIL; }

    cJSON *j_on = cJSON_GetObjectItem(body, "on");
    if (j_on && cJSON_IsBool(j_on)) {
        bool on = cJSON_IsTrue(j_on);
        int pin = moss_groups[8].light_pin;
        if (pin > 0) gpio_set_level(pin, on ? 1 : 0);
        moss_groups[8].is_light_on = on;
        moss_log_event(9, on ? MOSS_EVT_PUMP_ON : MOSS_EVT_PUMP_OFF, 0.0f);
        ESP_LOGI("NETWORK", "水泵手动%s", on ? "开启" : "关闭");
    }
    cJSON_Delete(body);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, "{\"code\":200,\"msg\":\"ok\"}", HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}
static const httpd_uri_t route_pump = {
    .uri = "/api/pump", .method = HTTP_POST, .handler = api_pump_handler, .user_ctx = NULL
};

// ── POST /api/set_schedule ───────────────────────────
// body: {group:1-9, fan_times, fan_duration, light_times, light_duration,
//         temp_min, temp_max, hum_min, hum_max}
static esp_err_t api_set_schedule_handler(httpd_req_t *req) {
    set_cors_headers(req);
    char buf[512];
    int len = req->content_len;
    if (len <= 0 || len >= (int)sizeof(buf)) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid body"); return ESP_FAIL; }
    if (httpd_req_recv(req, buf, len) <= 0)   { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Recv failed");  return ESP_FAIL; }
    buf[len] = '\0';
    cJSON *body = cJSON_Parse(buf);
    if (!body) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON"); return ESP_FAIL; }

    cJSON *j_group = cJSON_GetObjectItem(body, "group");
    if (!j_group || !cJSON_IsNumber(j_group)) { cJSON_Delete(body); httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing group"); return ESP_FAIL; }

    int g = (int)cJSON_GetNumberValue(j_group); // 1-9
    if (g < 1 || g > 9) { cJSON_Delete(body); httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Group 1-9 only"); return ESP_FAIL; }
    int idx = g - 1;

#define SET_IF_NUM(field, key) { cJSON *j = cJSON_GetObjectItem(body, key); if (j && cJSON_IsNumber(j)) field = (int)cJSON_GetNumberValue(j); }
#define SET_IF_FLT(field, key) { cJSON *j = cJSON_GetObjectItem(body, key); if (j && cJSON_IsNumber(j)) field = (float)cJSON_GetNumberValue(j); }

    SET_IF_NUM(moss_groups[idx].times_per_day,         "fan_times");
    SET_IF_NUM(moss_groups[idx].duration_sec,          "fan_duration");
    if (idx < 8) {
        SET_IF_NUM(moss_groups[idx].light_times_per_day,   "light_times");
        SET_IF_NUM(moss_groups[idx].light_duration_sec,    "light_duration");
        SET_IF_FLT(moss_groups[idx].temp_alert_min,        "temp_min");
        SET_IF_FLT(moss_groups[idx].temp_alert_max,        "temp_max");
        SET_IF_FLT(moss_groups[idx].hum_alert_min,         "hum_min");
        SET_IF_FLT(moss_groups[idx].hum_alert_max,         "hum_max");
    }
#undef SET_IF_NUM
#undef SET_IF_FLT

    cJSON_Delete(body);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, "{\"code\":200,\"msg\":\"ok\"}", HTTPD_RESP_USE_STRLEN);
    ESP_LOGI("NETWORK", "舱室%d 调度参数已更新", g);
    return ESP_OK;
}
static const httpd_uri_t route_set_schedule = {
    .uri = "/api/set_schedule", .method = HTTP_POST, .handler = api_set_schedule_handler, .user_ctx = NULL
};

// ── GET /api/history?group=N ─────────────────────────
// 从 SD 卡 CSV 读取最近 72 条小时历史数据，返回给小程序
#define SD_HIST_MAX 72
typedef struct { uint32_t elapsed; int day; float temp; float hum; } SdHistRow;

static esp_err_t api_history_handler(httpd_req_t *req) {
    set_cors_headers(req);
    // 解析 query string: ?group=N
    char query[32] = {0};
    httpd_req_get_url_query_str(req, query, sizeof(query));
    char gstr[4] = "1";
    httpd_query_key_value(query, "group", gstr, sizeof(gstr));
    int g = atoi(gstr);
    if (g < 1 || g > 8) g = 1;

    cJSON *root     = cJSON_CreateObject();
    cJSON *rows_arr = cJSON_CreateArray();
    cJSON_AddNumberToObject(root, "code",  200);
    cJSON_AddNumberToObject(root, "group", g);

    if (moss_sdcard_is_ready()) {
        char path[32];
        snprintf(path, sizeof(path), "/sdcard/g%d.csv", g);
        FILE *f = fopen(path, "r");
        if (f) {
            SdHistRow *buf = malloc(SD_HIST_MAX * sizeof(SdHistRow));
            if (buf) {
                int head = 0, count = 0;
                char line[64];
                fgets(line, sizeof(line), f); // 跳过 CSV 表头
                while (fgets(line, sizeof(line), f)) {
                    unsigned long e; int d; float t, h;
                    if (sscanf(line, "%lu,%d,%f,%f", &e, &d, &t, &h) == 4) {
                        int slot = head % SD_HIST_MAX;
                        buf[slot].elapsed = (uint32_t)e;
                        buf[slot].day     = d;
                        buf[slot].temp    = t;
                        buf[slot].hum     = h;
                        head++;
                        if (count < SD_HIST_MAX) count++;
                    }
                }
                // 按时间顺序输出
                int start = head - count;
                for (int i = 0; i < count; i++) {
                    int slot = (start + i) % SD_HIST_MAX;
                    cJSON *row = cJSON_CreateObject();
                    cJSON_AddNumberToObject(row, "elapsed", (double)buf[slot].elapsed);
                    cJSON_AddNumberToObject(row, "day",     buf[slot].day);
                    cJSON_AddNumberToObject(row, "temp",    buf[slot].temp);
                    cJSON_AddNumberToObject(row, "hum",     buf[slot].hum);
                    cJSON_AddItemToArray(rows_arr, row);
                }
                free(buf);
            }
            fclose(f);
        }
    }
    cJSON_AddItemToObject(root, "rows", rows_arr);
    char *json_str = cJSON_PrintUnformatted(root);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json_str, HTTPD_RESP_USE_STRLEN);
    free(json_str);
    cJSON_Delete(root);
    return ESP_OK;
}
static const httpd_uri_t route_history = {
    .uri = "/api/history", .method = HTTP_GET, .handler = api_history_handler, .user_ctx = NULL
};
void toggle_moss_ap_status(void) {
    if (!network_base_initialized) {
        ESP_ERROR_CHECK(esp_netif_init());
        ESP_ERROR_CHECK(esp_event_loop_create_default());
        esp_netif_create_default_wifi_ap();
        wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
        ESP_ERROR_CHECK(esp_wifi_init(&cfg));
        network_base_initialized = true;
    }

    if (!is_ap_on) {
        wifi_config_t wifi_config = {
            .ap = { .ssid = "Moss-AI", .ssid_len = 7, .channel = 1,
                    .password = "12345678", .max_connection = 4,
                    .authmode = WIFI_AUTH_WPA2_PSK },
        };
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &wifi_config));
        ESP_ERROR_CHECK(esp_wifi_start());
        httpd_config_t config = HTTPD_DEFAULT_CONFIG();
        config.max_uri_handlers = 9;
        if (httpd_start(&server, &config) == ESP_OK) {
            httpd_register_uri_handler(server, &route_sync_data);
            httpd_register_uri_handler(server, &route_control);
            httpd_register_uri_handler(server, &route_pump);
            httpd_register_uri_handler(server, &route_set_schedule);
            httpd_register_uri_handler(server, &route_history);
        }
        is_ap_on = true;
        ESP_LOGI("NETWORK", "局域网已开启! 手机可连接 Moss-AI");
    } else {
        if (server) { httpd_stop(server); server = NULL; }
        esp_wifi_stop();
        is_ap_on = false;
        ESP_LOGI("NETWORK", "局域网已关闭，进入低功耗模式");
    }
}
