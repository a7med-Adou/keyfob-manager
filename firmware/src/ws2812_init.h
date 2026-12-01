/* ws2812_init.h - PIO WS2812 setup shared by led.c. */
#ifndef KF_WS2812_INIT_H
#define KF_WS2812_INIT_H
#include "hardware/pio.h"
#include <stdbool.h>
#include <stdint.h>

void ws2812_program_init(PIO pio, uint sm, uint offset, uint pin,
                         float freq, bool rgbw);
#endif
