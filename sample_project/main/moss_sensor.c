// 文件名: main/moss_sensor.c
#include "moss_sensor.h"
#include "moss_config.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include <stdio.h>
#include "dht11.h"

// 统一的传感器配置函数 (这个函数绝对不能丢！)
void set_group_sensor(int group_index, int dht_pin) {
    if (group_index < 0 || group_index > 7) return;

    moss_groups[group_index].dht11_pin = dht_pin;
    moss_groups[group_index].current_temp = 0.0;
    moss_groups[group_index].current_hum = 0.0;
    
    // 初始化真正的硬件引脚
    if (dht11_init((gpio_num_t)dht_pin) == 0) {
        ESP_LOGI("SENSOR", "舱室 %d 传感器连接成功 (引脚:%d)", group_index + 1, dht_pin);
    } else {
        ESP_LOGE("SENSOR", "舱室 %d 传感器无响应！请检查红黑线和信号线 (引脚:%d)", group_index + 1, dht_pin);
    }
}

// 传感器采集与 SD 卡落盘引擎 (这就是本次升级的超级加强版任务)
void sensor_and_storage_task(void *pvParameter) {
    short raw_temp = 0, raw_humi = 0;
    uint32_t start_time = xTaskGetTickCount() * portTICK_PERIOD_MS / 1000;

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(10000)); // 每 10 秒巡检一次
        uint32_t current_time = xTaskGetTickCount() * portTICK_PERIOD_MS / 1000;
        
        // 计算当前是第几天 (86400秒 = 1天)
        int current_day = ((current_time - start_time) / 86400) + 1;

        for (int i = 0; i < 8; i++) {
            int current_pin = moss_groups[i].dht11_pin;
            if (current_pin == 0) continue; // 防御性编程：跳过未配置的引脚

            // 如果跨天了，重置今日极值，更新天数
            if (moss_groups[i].experiment_day != current_day) {
                moss_groups[i].experiment_day = current_day;
                moss_groups[i].day_max_temp = -100.0;
                moss_groups[i].day_min_temp = 100.0;
                moss_groups[i].history_count = 0; // 清空折线图缓存
            }

            if (dht11_read_data((gpio_num_t)current_pin, &raw_temp, &raw_humi) == 0) {
                float temp = (float)raw_temp / 10.0;
                float hum = (float)raw_humi / 10.0;

                // 1. 更新内存热数据 (实时值与极值)
                moss_groups[i].current_temp = temp;
                moss_groups[i].current_hum = hum;
                if(temp > moss_groups[i].day_max_temp) moss_groups[i].day_max_temp = temp;
                if(temp < moss_groups[i].day_min_temp) moss_groups[i].day_min_temp = temp;
                
                // 存一个点画折线图 (数组装满24个就不装了)
                if(moss_groups[i].history_count < 24) {
                    moss_groups[i].temp_history[moss_groups[i].history_count] = temp;
                    moss_groups[i].hum_history[moss_groups[i].history_count] = hum; 
                    moss_groups[i].history_count++;
                }

                // 2. 写入 SD 卡冷数据 (按组、按天独立文件)
                char file_path[64];
                sprintf(file_path, "/sdcard/G%d_Day%d.csv", i+1, current_day);
                
                FILE *f = fopen(file_path, "a");
                if (f != NULL) {
                    // 格式: 相对秒数, 温度, 湿度
                    fprintf(f, "%lu, %.1f, %.1f\n", current_time, temp, hum);
                    fclose(f);
                } else {
                    ESP_LOGE("SD", "无法写入文件 %s, 检查 SD 卡是否挂载", file_path);
                }
            }
            vTaskDelay(pdMS_TO_TICKS(1500)); // 避免单总线读取冲突
        }
    }
}