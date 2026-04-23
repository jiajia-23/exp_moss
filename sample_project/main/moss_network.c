#include "moss_network.h"
#include "moss_config.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_http_server.h"
#include "cJSON.h" // 引入官方的 JSON 打包神器
#include <string.h>

static bool network_base_initialized = false;
static bool is_ap_on = false;
static httpd_handle_t server = NULL;

// --- 接口: 将 8 个组的实时和统计数据发给小程序 ---
static esp_err_t api_sync_data_handler(httpd_req_t *req) {
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "code", 200);
    cJSON_AddStringToObject(root, "msg", "sync success");
    
    cJSON *data_array = cJSON_CreateArray();
    for(int i = 0; i < 8; i++) {
        cJSON *group_obj = cJSON_CreateObject();
        cJSON_AddNumberToObject(group_obj, "group", i + 1);
        cJSON_AddNumberToObject(group_obj, "temp", moss_groups[i].current_temp);
        cJSON_AddNumberToObject(group_obj, "hum", moss_groups[i].current_hum);
        cJSON_AddNumberToObject(group_obj, "day", moss_groups[i].experiment_day);
        cJSON_AddNumberToObject(group_obj, "max_temp", moss_groups[i].day_max_temp);
        cJSON_AddNumberToObject(group_obj, "min_temp", moss_groups[i].day_min_temp);
        
        // 甚至可以把数组传回去画图
        cJSON *history_array = cJSON_CreateFloatArray(moss_groups[i].temp_history, moss_groups[i].history_count);
        cJSON_AddItemToObject(group_obj, "history_temp", history_array);

        cJSON_AddItemToArray(data_array, group_obj);
    }
    cJSON_AddItemToObject(root, "data", data_array);

    char *json_string = cJSON_PrintUnformatted(root);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json_string, HTTPD_RESP_USE_STRLEN);

    free(json_string); // 务必释放内存
    cJSON_Delete(root);
    ESP_LOGI("NETWORK", "已向小程序下发全量同步数据!");
    return ESP_OK;
}

static const httpd_uri_t route_sync_data = {
    .uri = "/api/status", .method = HTTP_GET, .handler = api_sync_data_handler, .user_ctx = NULL
};

// --- 热点动态开关逻辑 (供 BOOT 按键调用) ---
void toggle_moss_ap_status(void) {
    if(!network_base_initialized) {
        ESP_ERROR_CHECK(esp_netif_init());
        ESP_ERROR_CHECK(esp_event_loop_create_default());
        esp_netif_create_default_wifi_ap();
        wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
        ESP_ERROR_CHECK(esp_wifi_init(&cfg));
        network_base_initialized = true;
    }

    if (!is_ap_on) {
        // 开启热点
        wifi_config_t wifi_config = {
            .ap = { .ssid = "Moss-AI", .ssid_len = 7, .channel = 1, .password = "12345678", .max_connection = 4, .authmode = WIFI_AUTH_WPA2_PSK },
        };
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &wifi_config));
        ESP_ERROR_CHECK(esp_wifi_start());
        
        httpd_config_t config = HTTPD_DEFAULT_CONFIG();
        if (httpd_start(&server, &config) == ESP_OK) {
            httpd_register_uri_handler(server, &route_sync_data);
        }
        is_ap_on = true;
        ESP_LOGI("NETWORK", "🟢 局域网已开启! 手机可连接 Moss-AI");
    } else {
        // 关闭热点 (节能降温)
        if(server) { httpd_stop(server); server = NULL; }
        esp_wifi_stop();
        is_ap_on = false;
        ESP_LOGI("NETWORK", "🔴 局域网已关闭，进入低功耗沉浸采集模式");
    }
}