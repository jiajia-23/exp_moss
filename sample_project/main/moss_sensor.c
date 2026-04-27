// 文件名: main/moss_sensor.c
#include "moss_sensor.h"
#include "moss_config.h"
#include "moss_fan.h"
#include "moss_sdcard.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include <stdio.h>
#include "dht11.h"
#include "nvs_flash.h"
#include "nvs.h"

#define NVS_NAMESPACE  "moss"
#define NVS_KEY_START  "exp_start"  // 存实验起始的 tick 秒数（以上电时刻为基准）

// 从 NVS 读取实验起始时间戳，若不存在则写入当前时刻
static uint32_t load_or_init_start_time(void) {
    nvs_handle_t handle;
    uint32_t saved = 0;
    uint32_t now_sec = xTaskGetTickCount() * portTICK_PERIOD_MS / 1000;

    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) return now_sec;

    err = nvs_get_u32(handle, NVS_KEY_START, &saved);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        // 第一次上电，以当前 tick 为起点写入
        nvs_set_u32(handle, NVS_KEY_START, now_sec);
        nvs_commit(handle);
        saved = now_sec;
        ESP_LOGI("SENSOR", "实验计时器首次初始化，从第 1 天开始");
    } else {
        // NVS 里已有起始时间——说明是重启，保持原来的天数
        ESP_LOGI("SENSOR", "从 NVS 恢复实验计时，起始时间戳: %lu 秒", (unsigned long)saved);
    }
    nvs_close(handle);
    return saved;
}

// 外部调用：重置实验（从第1天重新开始）
void reset_experiment_timer(void) {
    nvs_handle_t handle;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle) == ESP_OK) {
        uint32_t now_sec = xTaskGetTickCount() * portTICK_PERIOD_MS / 1000;
        nvs_set_u32(handle, NVS_KEY_START, now_sec);
        nvs_commit(handle);
        nvs_close(handle);
        ESP_LOGI("SENSOR", "实验计时器已重置");
    }
}

// 统一的传感器配置函数
void set_group_sensor(int group_index, int dht_pin) {
    if (group_index < 0 || group_index > 7) return;

    moss_groups[group_index].dht11_pin = dht_pin;
    moss_groups[group_index].current_temp = 0.0;
    moss_groups[group_index].current_hum = 0.0;
    
    if (dht11_init((gpio_num_t)dht_pin) == 0) {
        ESP_LOGI("SENSOR", "舱室 %d 传感器连接成功 (引脚:%d)", group_index + 1, dht_pin);
    } else {
        ESP_LOGE("SENSOR", "舱室 %d 传感器无响应！请检查红黑线和信号线 (引脚:%d)", group_index + 1, dht_pin);
    }
}

// 传感器采集任务
void sensor_and_storage_task(void *pvParameter) {
    short raw_temp = 0, raw_humi = 0;

    // 从 NVS 加载或初始化实验起始时间（重启不清零）
    uint32_t exp_start_sec = load_or_init_start_time();
    uint32_t last_logged_hour = UINT32_MAX; // 上一次写入 SD 卡的小时编号

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(10000));
        uint32_t current_time = xTaskGetTickCount() * portTICK_PERIOD_MS / 1000;

        // 用真实累积秒数计算天数（重启后 current_time 小于 exp_start_sec 时视为第1天）
        uint32_t elapsed = (current_time >= exp_start_sec)
                           ? (current_time - exp_start_sec)
                           : 0;
        int current_day = (int)(elapsed / 86400) + 1;

        for (int i = 0; i < 9; i++) {
            int current_pin = moss_groups[i].dht11_pin;
            if (current_pin == 0) continue;

            if (moss_groups[i].experiment_day != current_day) {
                moss_groups[i].experiment_day = current_day;
                moss_groups[i].day_max_temp = -100.0f;
                moss_groups[i].day_min_temp =  100.0f;
                moss_groups[i].history_count = 0;
            }

            if (dht11_read_data((gpio_num_t)current_pin, &raw_temp, &raw_humi) == 0) {
                float temp = (float)raw_temp / 10.0f;
                float hum  = (float)raw_humi / 10.0f;

                moss_groups[i].current_temp = temp;
                moss_groups[i].current_hum  = hum;
                ESP_LOGI("SENSOR", "舱室 %d | Day%d | 温度: %.1f°C | 湿度: %.1f%%",
                         i + 1, current_day, temp, hum);

                if (temp > moss_groups[i].day_max_temp) moss_groups[i].day_max_temp = temp;
                if (temp < moss_groups[i].day_min_temp) moss_groups[i].day_min_temp = temp;

                if (moss_groups[i].history_count < 24) {
                    moss_groups[i].temp_history[moss_groups[i].history_count] = temp;
                    moss_groups[i].hum_history[moss_groups[i].history_count]  = hum;
                    moss_groups[i].history_count++;
                }

                // — 告警检测 —
                if (moss_groups[i].temp_alert_max > 0 && temp > moss_groups[i].temp_alert_max) {
                    moss_log_event((uint8_t)(i + 1), MOSS_EVT_TEMP_HIGH, temp);
                    moss_sdcard_write_event((uint8_t)(i+1), MOSS_EVT_TEMP_HIGH, elapsed, temp);
                    ESP_LOGW("ALERT", "舱室%d 温度过高: %.1f°C > 上限%.1f°C", i+1, temp, moss_groups[i].temp_alert_max);
                }
                if (moss_groups[i].temp_alert_min > 0 && temp < moss_groups[i].temp_alert_min) {
                    moss_log_event((uint8_t)(i + 1), MOSS_EVT_TEMP_LOW, temp);
                    moss_sdcard_write_event((uint8_t)(i+1), MOSS_EVT_TEMP_LOW, elapsed, temp);
                    ESP_LOGW("ALERT", "舱室%d 温度过低: %.1f°C < 下限%.1f°C", i+1, temp, moss_groups[i].temp_alert_min);
                }
                if (moss_groups[i].hum_alert_max > 0 && hum > moss_groups[i].hum_alert_max) {
                    moss_log_event((uint8_t)(i + 1), MOSS_EVT_HUM_HIGH, hum);
                    moss_sdcard_write_event((uint8_t)(i+1), MOSS_EVT_HUM_HIGH, elapsed, hum);
                    ESP_LOGW("ALERT", "舱室%d 湿度过高: %.1f%% > 上限%.1f%%", i+1, hum, moss_groups[i].hum_alert_max);
                }
                if (moss_groups[i].hum_alert_min > 0 && hum < moss_groups[i].hum_alert_min) {
                    moss_log_event((uint8_t)(i + 1), MOSS_EVT_HUM_LOW, hum);
                    moss_sdcard_write_event((uint8_t)(i+1), MOSS_EVT_HUM_LOW, elapsed, hum);
                    ESP_LOGW("ALERT", "舱室%d 湿度过低: %.1f%% < 下限%.1f%%", i+1, hum, moss_groups[i].hum_alert_min);
                }
            }
            vTaskDelay(pdMS_TO_TICKS(1500));
        }

        // 每小时写一次 SD 卡（整个实验周期内不丢失数据）
        uint32_t current_hour = elapsed / 3600;
        if (current_hour != last_logged_hour) {
            last_logged_hour = current_hour;
            for (int i = 0; i < 8; i++) {
                if (moss_groups[i].dht11_pin == 0) continue;
                if (moss_groups[i].current_temp <= 0.0f) continue;
                moss_sdcard_write_hourly(
                    i, elapsed, current_day,
                    moss_groups[i].current_temp,
                    moss_groups[i].current_hum
                );
            }
            if (moss_sdcard_is_ready()) {
                ESP_LOGI("SENSOR", "SD卡小时备份: Day%d 第%lu小时",
                         current_day, (unsigned long)current_hour);
            }
        }
    }
}