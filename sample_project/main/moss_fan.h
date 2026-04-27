#ifndef MOSS_FAN_H
#define MOSS_FAN_H

#include "moss_config.h"

void set_group_schedule(int group_index, int pin, int times, int duration);
void set_group_light(int group_index, int light_pin);
void hardware_schedule_task(void *pvParameter);
void moss_log_event(uint8_t group, MossEventType type, float value);

#endif
