
// 引入你的三大模块图纸
#include "moss_config.h"
#include "moss_fan.h"
#include "moss_sensor.h"
#include "moss_network.h"
#include "moss_sdcard.h"
#include <stdio.h>
#include "esp_log.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h" // 必须包含 GPIO 库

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
MossGroupConfig moss_groups[9]; // [0-7]=舱室, [8]=水泵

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
    
    // 舱室 1 (风扇:IO4, DHT11:IO19)
    set_group_schedule(0, 4,  1440, 30);  
    set_group_sensor(0, 19); 

    // 舱室 2 (风扇:IO5, DHT11:IO20)
    set_group_schedule(1, 5,  1440, 30);  
    set_group_sensor(1, 20);

    // 舱室 3 (风扇:IO6, DHT11:IO21)
    set_group_schedule(2, 6,  1440, 30);  
    set_group_sensor(2, 21);

    // 舱室 4 (风扇:IO7, DHT11:IO46)
    set_group_schedule(3, 7,  1440, 30);  
    set_group_sensor(3, 46);

    // 舱室 5 (风扇:IO15, DHT11:IO48)
    set_group_schedule(4, 15, 1440, 30);  
    set_group_sensor(4, 48);

    // 舱室 6 (风扇:IO16, DHT11:IO35)
    set_group_schedule(5, 16, 1440, 30);  
    set_group_sensor(5, 35);

    // 舱室 7 (风扇:IO17, DHT11:IO36)
    set_group_schedule(6, 17, 1440, 30);  
    set_group_sensor(6, 36);

    // 舱室 8 (风扇:IO18, DHT11:IO37)
    set_group_schedule(7, 18, 1440, 30);  
    set_group_sensor(7, 37);

    // =========================================================================
    // 3. 配置 8 路灯带引脚 (与对应舱室风扇同步开关)
    // set_group_light(组索引0-7, 灯带引脚);
    // =========================================================================
    set_group_light(0, 38);
    set_group_light(1, 39);
    set_group_light(2, 40);
    set_group_light(3, 41);
    set_group_light(4, 42);
    set_group_light(5, 1);
    set_group_light(6, 2);
    set_group_light(7, 3);

    // 水泵 (IO47, 推挽输出高电平有效，走灯带通道)
    // 每天 4 次（每 6 小时一次），每次运行 30 秒
    set_group_schedule(8, -1, 4, 30);
    set_group_light(8, 47);

    // 4. 启动硬件调度和采集引擎
    xTaskCreate(hardware_schedule_task, "fan_task",    4096, NULL, 5, NULL);
    xTaskCreate(sensor_and_storage_task, "data_task",  8192, NULL, 4, NULL); // 含文件 I/O 需要更大栈
    xTaskCreate(button_listen_task,      "btn_task",   4096, NULL, 3, NULL);

    // 5. 初始化 SD 卡（在 WiFi 开启前就挂载，避免 SPI 失败）
    if (!moss_sdcard_init()) {
        ESP_LOGW("MAIN", "SD 卡未就绪，将仅使用内存存储");
    }

    // 6. 上电自动开启 WiFi 热点（无需按 BOOT 键）
    toggle_moss_ap_status();

    ESP_LOGI("MAIN", "所有引擎已点火，系统交接给 FreeRTOS 调度。");
}