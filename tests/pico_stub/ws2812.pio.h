#ifndef STUB_WS2812_PIO_H
#define STUB_WS2812_PIO_H
#include "hardware/pio.h"
static const uint16_t ws2812_program_instructions[] = {0};
static const pio_program_t ws2812_program = { .instructions = ws2812_program_instructions, .length = 0, .origin = -1 };
static inline pio_sm_config ws2812_program_get_default_config(uint offset) {
    (void)offset; return pio_get_default_sm_config();
}
#endif
