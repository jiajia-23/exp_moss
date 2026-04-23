// 文件名: main/moss_sensor.h
#ifndef MOSS_SENSOR_H
#define MOSS_SENSOR_H

void set_group_sensor(int group_index, int dht_pin);
void sensor_and_storage_task(void *pvParameter);

#endif