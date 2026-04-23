
// 引入你的三大模块图纸
#include "moss_config.h"
#include "moss_fan.h"
#include "moss_sensor.h"
#include "moss_network.h" 
#include <stdio.h>
#include "esp_log.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h" // 必须包含 GPIO 库

#include "moss_config.h"
#include "moss_fan.h"
#include "moss_sensor.h"
#include "moss_network.h" 

#define BOOT_BUTTON_PIN 0 // BOOT 键对应的引脚

// 物理按键监听引擎 (专门用来开关热点)
void button_listen_task(void *pvParameter) {
    gpio_set_direction(BOOT_BUTTON_PIN, GPIO_MODE_INPUT);
    bool last_state = true; // BOOT 键默认高电平，按下变低电平

    while (1) {
        bool current_state = gpio_get_level(BOOT_BUTTON_PIN);
        
        // 检测到按键按下 (下降沿)
        if (last_state == true && current_state == false) {
            vTaskDelay(pdMS_TO_TICKS(50)); // 软件防抖去噪
            if (gpio_get_level(BOOT_BUTTON_PIN) == false) {
                
                // 触发网络开关！
                toggle_moss_ap_status();

                // 死等手指松开，防止连击
                while(gpio_get_level(BOOT_BUTTON_PIN) == false) {
                    vTaskDelay(pdMS_TO_TICKS(10));
                }
            }
        }
        last_state = current_state;
        vTaskDelay(pdMS_TO_TICKS(20)); 
    }
}





// 实例化全局变量 (8个舱室的配置图纸)
MossGroupConfig moss_groups[8];

void app_main(void) {
    ESP_LOGI("MAIN", "Moss-AI 生态舱底层系统启动...");

    // 1. 初始化 NVS 闪存 (Wi-Fi 模块和网络底层必背的固定动作，不可省)
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
      ESP_ERROR_CHECK(nvs_flash_erase());
      ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    // =========================================================================
    // 2. 初始化 8 组对照实验的引脚和策略
    // 参数说明: 
    // set_group_schedule(组索引0-7, 风扇引脚, 每天通风次数, 单次通风秒数);
    // set_group_sensor(组索引0-7, DHT11引脚);
    // =========================================================================
    
    // 舱室 1 (IO4, IO8)
    set_group_schedule(0, 4,  8640, 5);  
    set_group_sensor(0, 8); 

    // 舱室 2 (IO5, IO9)
    set_group_schedule(1, 5,  4, 60);  
    set_group_sensor(1, 9);

    // 舱室 3 (IO6, IO10)
    set_group_schedule(2, 6,  4, 60);  
    set_group_sensor(2, 10);

    // 舱室 4 (IO7, IO11)
    set_group_schedule(3, 7,  4, 60);  
    set_group_sensor(3, 11);

    // 舱室 5 (IO15, IO12)
    set_group_schedule(4, 15, 4, 60);  
    set_group_sensor(4, 12);

    // 舱室 6 (IO16, IO13)
    set_group_schedule(5, 16, 4, 60);  
    set_group_sensor(5, 13);

    // 舱室 7 (IO17, IO14)
    set_group_schedule(6, 17, 4, 60);  
    set_group_sensor(6, 14);

    // 舱室 8 (IO18, IO21)
    set_group_schedule(7, 18, 4, 60);  
    set_group_sensor(7, 21);


  

    // 4. 启动硬件调度和采集引擎
    xTaskCreate(hardware_schedule_task, "fan_task", 4096, NULL, 5, NULL);
    xTaskCreate(sensor_and_storage_task, "data_task", 4096, NULL, 4, NULL);
    xTaskCreate(sensor_and_storage_task, "data_task", 4096, NULL, 4, NULL);
    ESP_LOGI("MAIN", "所有引擎已点火，系统交接给 FreeRTOS 调度。");
}