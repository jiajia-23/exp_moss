// 文件名: main/moss_fan.c
#include "moss_fan.h"
#include "moss_config.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_log.h"

// 统一的通风配置函数
void set_group_schedule(int group_index, int pin, int times, int duration) {
    if (group_index < 0 || group_index > 7) return; 
    
    moss_groups[group_index].fan_pin = pin;
    moss_groups[group_index].times_per_day = times;
    moss_groups[group_index].duration_sec = duration;
    moss_groups[group_index].is_fan_on = false;
    moss_groups[group_index].last_fan_time = 0; 
    
    gpio_reset_pin(pin);
    gpio_set_direction(pin, GPIO_MODE_INPUT_OUTPUT_OD);
    gpio_set_level(pin, 1); 
    
    ESP_LOGI("FAN_CTRL", "舱室 %d 风扇配置完成 (引脚:%d)", group_index + 1, pin);
}

// 调度引擎任务
void hardware_schedule_task(void *pvParameter) {
    while (1) {
        uint32_t current_time_sec = xTaskGetTickCount() * portTICK_PERIOD_MS / 1000;

        for (int i = 0; i < 8; i++) {
            if (moss_groups[i].times_per_day == 0) continue;

            uint32_t interval_sec = 86400 / moss_groups[i].times_per_day; 

            if (moss_groups[i].is_fan_on) {
                if (current_time_sec - moss_groups[i].last_fan_time >= moss_groups[i].duration_sec) {
                    gpio_set_level(moss_groups[i].fan_pin, 1); 
                    moss_groups[i].is_fan_on = false;
                    moss_groups[i].last_fan_time = current_time_sec;
                    ESP_LOGI("FAN_CTRL", "舱室 %d 风扇关闭", i + 1);
                }
            } else {
                uint32_t off_duration = interval_sec - moss_groups[i].duration_sec;
                if (current_time_sec - moss_groups[i].last_fan_time >= off_duration) {
                    gpio_set_level(moss_groups[i].fan_pin, 0); 
                    moss_groups[i].is_fan_on = true;
                    moss_groups[i].last_fan_time = current_time_sec;
                    ESP_LOGI("FAN_CTRL", "舱室 %d 风扇开启", i + 1);
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(1000)); 
    }
}