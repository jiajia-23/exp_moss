// 文件名: main/moss_sensor.h
#ifndef MOSS_SENSOR_H
#define MOSS_SENSOR_H

void set_group_sensor(int group_index, int dht_pin);
void sensor_and_storage_task(void *pvParameter);
void reset_experiment_timer(void);  // 重置实验天数至第1天（写入NVS）

#endif