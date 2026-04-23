#ifndef MOSS_CONFIG_H
#define MOSS_CONFIG_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    // 1. 通风控制参数
    int fan_pin;            
    int times_per_day;      
    int duration_sec;       
    bool is_fan_on;         
    uint32_t last_fan_time; 

    // 2. 实时传感参数
    int dht11_pin;          
    float current_temp;     
    float current_hum;      

    // 👇 3. 新增：每日统计与历史曲线 (供小程序拉取)
    int experiment_day;       // 实验进行到了第几天
    float day_max_temp;       // 今日最高温
    float day_min_temp;       // 今日最低温
    float day_avg_temp;       // 今日平均温
    float temp_history[24];   // 留给小程序画图的采样点
    float hum_history[24];
    int history_count;        // 当前采样点计数
} MossGroupConfig;

extern MossGroupConfig moss_groups[8]; 

#endif