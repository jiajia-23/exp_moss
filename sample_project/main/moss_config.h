#ifndef MOSS_CONFIG_H
#define MOSS_CONFIG_H

#include <stdbool.h>
#include <stdint.h>

// ── 事件日志 ──────────────────────────────────────────
#define MOSS_EVENT_LOG_SIZE 60

typedef enum {
    MOSS_EVT_FAN_ON    = 0,
    MOSS_EVT_FAN_OFF   = 1,
    MOSS_EVT_LIGHT_ON  = 2,
    MOSS_EVT_LIGHT_OFF = 3,
    MOSS_EVT_PUMP_ON   = 4,
    MOSS_EVT_PUMP_OFF  = 5,
    MOSS_EVT_TEMP_HIGH = 6,
    MOSS_EVT_TEMP_LOW  = 7,
    MOSS_EVT_HUM_HIGH  = 8,
    MOSS_EVT_HUM_LOW   = 9,
} MossEventType;

typedef struct {
    uint8_t  group;      // 1-8 = 舱室, 9 = 水泵
    uint8_t  type;       // MossEventType
    uint32_t time_sec;   // 系统 tick 秒数
    float    value;      // 告警触发值（非告警事件填 0）
} MossEvent;

// ── 舱室配置 ──────────────────────────────────────────
typedef struct {
    // --- 风扇 ---
    int fan_pin;
    int times_per_day;
    int duration_sec;
    bool is_fan_on;
    uint32_t last_fan_time;

    // --- 灯带（独立调度） ---
    int light_pin;
    bool is_light_on;
    bool manual_override;
    int  light_times_per_day;   // 灯每天开关次数
    int  light_duration_sec;    // 灯单次亮灯秒数
    uint32_t last_light_time;
    bool is_light_scheduled_on; // 调度器内部跟踪灯的状态

    // --- 传感器 ---
    int dht11_pin;
    float current_temp;
    float current_hum;

    // --- 每日统计 ---
    int experiment_day;
    float day_max_temp;
    float day_min_temp;
    float day_avg_temp;
    float temp_history[24];
    float hum_history[24];
    int history_count;

    // --- 告警阈值（0 = 不启用）---
    float temp_alert_min;
    float temp_alert_max;
    float hum_alert_min;
    float hum_alert_max;
} MossGroupConfig;

extern MossGroupConfig moss_groups[9];        // [0-7]=舱室, [8]=水泵
extern MossEvent       moss_event_log[MOSS_EVENT_LOG_SIZE];
extern int             moss_event_head;       // 下一个写入位置
extern int             moss_event_count;      // 已有条目数（上限 MOSS_EVENT_LOG_SIZE）

#endif
