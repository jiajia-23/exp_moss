#ifndef __DHT11_H
#define __DHT11_H

#include "driver/gpio.h" 
#include "esp_log.h"

// 改造为带引脚参数的函数声明
uint8_t dht11_init(gpio_num_t pin);                                  
uint8_t dht11_read_data(gpio_num_t pin, short *temp, short *humi);   

#endif