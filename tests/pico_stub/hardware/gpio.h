#ifndef HARDWARE_GPIO_H
#define HARDWARE_GPIO_H
#include <stdint.h>
#include <stdbool.h>
typedef enum { GPIO_IN = 0, GPIO_OUT = 1 } gpio_dir_t;
static inline void gpio_init(uint32_t pin) { (void)pin; }
static inline void gpio_set_dir(uint32_t pin, gpio_dir_t dir) { (void)pin; (void)dir; }
static inline void gpio_pull_up(uint32_t pin) { (void)pin; }
static inline bool gpio_get(uint32_t pin) { (void)pin; return false; }
#endif
