// 文件名: main/moss_fan.h
#ifndef MOSS_FAN_H
#define MOSS_FAN_H

void set_group_schedule(int group_index, int pin, int times, int duration);
void hardware_schedule_task(void *pvParameter);

#endif