#pragma once
#include "spi_master.h"
using gpio_num_t = int;
constexpr int GPIO_NUM_8=8, GPIO_NUM_9=9, GPIO_NUM_10=10, GPIO_NUM_11=11, GPIO_NUM_12=12, GPIO_NUM_13=13;
constexpr int GPIO_MODE_OUTPUT=1, GPIO_MODE_INPUT=2;
struct gpio_config_t { int mode; uint64_t pin_bit_mask; };
esp_err_t gpio_config(const gpio_config_t*);
esp_err_t gpio_sleep_sel_dis(gpio_num_t);
int gpio_set_level(gpio_num_t,int);
int gpio_get_level(gpio_num_t);
