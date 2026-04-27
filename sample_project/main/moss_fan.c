// 文件名: main/moss_fan.c
#include "moss_fan.h"
#include "moss_config.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_log.h"

// 事件日志全局变量（声明在 moss_config.h）
MossEvent moss_event_log[MOSS_EVENT_LOG_SIZE];
int       moss_event_head  = 0;
int       moss_event_count = 0;

// 写入一条事件到环形缓冲区
void moss_log_event(uint8_t group, MossEventType type, float value) {
    moss_event_log[moss_event_head].group    = group;
    moss_event_log[moss_event_head].type     = (uint8_t)type;
    moss_event_log[moss_event_head].time_sec = xTaskGetTickCount() * portTICK_PERIOD_MS / 1000;
    moss_event_log[moss_event_head].value    = value;
    moss_event_head = (moss_event_head + 1) % MOSS_EVENT_LOG_SIZE;
    if (moss_event_count < MOSS_EVENT_LOG_SIZE) moss_event_count++;
}

// 风扇引脚配置
void set_group_schedule(int group_index, int pin, int times, int duration) {
    if (group_index < 0 || group_index > 8) return;
    moss_groups[group_index].fan_pin       = pin;
    moss_groups[group_index].times_per_day = times;
    moss_groups[group_index].duration_sec  = duration;
    moss_groups[group_index].is_fan_on     = false;
    moss_groups[group_index].last_fan_time = 0;
    if (pin >= 0) {
        gpio_reset_pin(pin);
        gpio_set_direction(pin, GPIO_MODE_INPUT_OUTPUT_OD);
        gpio_set_level(pin, 1);
        ESP_LOGI("FAN_CTRL", "舱室 %d 风扇配置完成 (引脚:%d)", group_index + 1, pin);
    } else {
        ESP_LOGI("FAN_CTRL", "舱室 %d 无风扇，仅启用调度时序", group_index + 1);
    }
}

// 灯带引脚配置（同时设置默认灯光调度：每天1次，亮12小时）
void set_group_light(int group_index, int light_pin) {
    if (group_index < 0 || group_index > 8) return;
    moss_groups[group_index].light_pin  = light_pin;
    moss_groups[group_index].is_light_on = false;

    // 舱室0-7 设置独立默认灯光调度（12h亮/12h灭）
    // 舱室8（水泵）不需要独立灯光调度，light_times_per_day 保持0
    if (group_index < 8) {
        moss_groups[group_index].light_times_per_day   = 1;
        moss_groups[group_index].light_duration_sec    = 43200; // 12小时
        moss_groups[group_index].last_light_time       = 0;
        moss_groups[group_index].is_light_scheduled_on = false;
    }

    gpio_reset_pin(light_pin);
    gpio_set_direction(light_pin, GPIO_MODE_OUTPUT);
    gpio_set_level(light_pin, 0);
    ESP_LOGI("LIGHT", "舱室 %d 灯带配置完成 (引脚:%d)", group_index + 1, light_pin);
}

// ── 内部辅助：推进单个调度通道 ──────────────────────────────
static void run_schedule_channel(
    int group_num,          // 日志用组号 (1-based)
    uint32_t now,
    bool    *is_on,
    uint32_t *last_time,
    int      times_per_day,
    int      duration_sec,
    int      gpio_pin,
    bool     open_drain,    // 风扇=true（低有效），灯/泵=false（高有效）
    MossEventType evt_on,
    MossEventType evt_off,
    bool    *mirror_is_on   // 可选：同步更新另一个状态标志（如 is_light_on）
) {
    if (times_per_day <= 0) return;
    uint32_t interval = 86400u / (uint32_t)times_per_day;
    uint32_t dur      = (uint32_t)duration_sec;
    if (dur >= interval) dur = (interval > 1) ? (interval - 1) : 1;
    uint32_t off_dur  = interval - dur;

    if (*is_on) {
        if (now - *last_time >= dur) {
            if (gpio_pin >= 0) gpio_set_level(gpio_pin, open_drain ? 1 : 0);
            *is_on = false;
            if (mirror_is_on) *mirror_is_on = false;
            *last_time = now;
            moss_log_event((uint8_t)group_num, evt_off, 0.0f);
        }
    } else {
        if (now - *last_time >= off_dur) {
            if (gpio_pin >= 0) gpio_set_level(gpio_pin, open_drain ? 0 : 1);
            *is_on = true;
            if (mirror_is_on) *mirror_is_on = true;
            *last_time = now;
            moss_log_event((uint8_t)group_num, evt_on, 0.0f);
        }
    }
}

// ── 调度主任务 ────────────────────────────────────────────
void hardware_schedule_task(void *pvParameter) {
    while (1) {
        uint32_t now = xTaskGetTickCount() * portTICK_PERIOD_MS / 1000;

        // 舱室 0-7：风扇 & 灯带 完全独立调度
        for (int i = 0; i < 8; i++) {
            if (moss_groups[i].manual_override) continue;

            // 风扇通道
            if (moss_groups[i].fan_pin >= 0 && moss_groups[i].times_per_day > 0) {
                run_schedule_channel(
                    i + 1, now,
                    &moss_groups[i].is_fan_on, &moss_groups[i].last_fan_time,
                    moss_groups[i].times_per_day, moss_groups[i].duration_sec,
                    moss_groups[i].fan_pin, true,
                    MOSS_EVT_FAN_ON, MOSS_EVT_FAN_OFF, NULL
                );
            }

            // 灯带通道（独立时序）
            if (moss_groups[i].light_pin > 0 && moss_groups[i].light_times_per_day > 0) {
                run_schedule_channel(
                    i + 1, now,
                    &moss_groups[i].is_light_scheduled_on, &moss_groups[i].last_light_time,
                    moss_groups[i].light_times_per_day, moss_groups[i].light_duration_sec,
                    moss_groups[i].light_pin, false,
                    MOSS_EVT_LIGHT_ON, MOSS_EVT_LIGHT_OFF, &moss_groups[i].is_light_on
                );
            }
        }

        // 水泵（组8）：用 fan-schedule 字段驱动 light_pin
        {
            int i = 8;
            if (!moss_groups[i].manual_override &&
                moss_groups[i].times_per_day > 0 &&
                moss_groups[i].light_pin > 0) {
                run_schedule_channel(
                    9, now,
                    &moss_groups[i].is_fan_on, &moss_groups[i].last_fan_time,
                    moss_groups[i].times_per_day, moss_groups[i].duration_sec,
                    moss_groups[i].light_pin, false,
                    MOSS_EVT_PUMP_ON, MOSS_EVT_PUMP_OFF, &moss_groups[i].is_light_on
                );
            }
        }

        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
