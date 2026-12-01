#ifndef HARDWARE_CLOCKS_H
#define HARDWARE_CLOCKS_H
#include <stdint.h>
typedef enum { clk_sys = 0, clk_peri } clock_index_t;
static inline uint32_t clock_get_hz(clock_index_t idx) { (void)idx; return 150000000u; }
#endif
