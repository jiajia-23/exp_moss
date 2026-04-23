#include "dht11.h"

// 内部函数也全部加上 pin 参数
static void dht11_reset(gpio_num_t pin) {
    gpio_set_level(pin, 0);            
    esp_rom_delay_us(25000);    
    gpio_set_level(pin, 1);            
    esp_rom_delay_us(30);       
}

static uint8_t dht11_check(gpio_num_t pin) {
    uint8_t retry = 0;
    while (gpio_get_level(pin) && retry < 100) { retry++; esp_rom_delay_us(1); }
    if (retry >= 100) return 1;
    retry = 0;
    while (!gpio_get_level(pin) && retry < 100) { retry++; esp_rom_delay_us(1); }
    if (retry >= 100) return 1;
    return 0;
}

static uint8_t dht11_read_bit(gpio_num_t pin) {
    uint8_t retry = 0;
    while (gpio_get_level(pin) && retry < 100) { retry++; esp_rom_delay_us(1); }
    retry = 0;
    while (!gpio_get_level(pin) && retry < 100) { retry++; esp_rom_delay_us(1); }
    esp_rom_delay_us(40);               
    return gpio_get_level(pin) ? 1 : 0;
}

static uint8_t dht11_read_byte(gpio_num_t pin) {
    uint8_t i, data = 0;
    for (i = 0; i < 8; i++) {
        data <<= 1;                 
        data |= dht11_read_bit(pin);   
    }
    return data;
}

// 暴露给上层的带参读取函数
uint8_t dht11_read_data(gpio_num_t pin, short *temp, short *humi) {
    uint8_t buf[5];
    short raw_temp = 0, raw_humi = 0;
    dht11_reset(pin);
    if (dht11_check(pin) == 0) {
        for (int i = 0; i < 5; i++) { buf[i] = dht11_read_byte(pin); }
        if ((buf[0] + buf[1] + buf[2] + buf[3]) == buf[4]) {
            raw_humi = buf[0] * 10 + buf[1];    			
            if (buf[3] & 0x80) {
                raw_temp = buf[2] * 10 + (buf[3] & 0x7F);
                raw_temp = -raw_temp;
            } else {
                raw_temp = buf[2] * 10 + buf[3];  			
            }
            *humi = raw_humi;
            *temp = raw_temp;
            return 0; // 成功
        }
    }
    return 1; // 失败
}

// 暴露给上层的带参初始化函数
uint8_t dht11_init(gpio_num_t pin) {
    gpio_config_t gpio_init_struct = {
        .intr_type = GPIO_INTR_DISABLE,             
        .mode = GPIO_MODE_INPUT_OUTPUT_OD, // 开漏输出，对单总线极其重要         
        .pull_up_en = GPIO_PULLUP_ENABLE,           
        .pull_down_en = GPIO_PULLDOWN_DISABLE,      
        .pin_bit_mask = 1ULL << pin  
    };
    gpio_config(&gpio_init_struct);                             
    dht11_reset(pin);
    return dht11_check(pin);
}