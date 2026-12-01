#ifndef HARDWARE_PIO_H
#define HARDWARE_PIO_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
typedef unsigned int uint; /* SDK typedef */
typedef struct pio_hw *PIO;
extern struct pio_hw pio0_hw, pio1_hw;
#define pio0 ((PIO)&pio0_hw)
#define pio1 ((PIO)&pio1_hw)
typedef struct { uint32_t clkdiv, execctrl, shiftctrl, pinctrl; } pio_sm_config;
typedef struct { const uint16_t *instructions; uint8_t length; int8_t origin; } pio_program_t;
enum { PIO_FIFO_JOIN_NONE = 0, PIO_FIFO_JOIN_TX = 1, PIO_FIFO_JOIN_RX = 2 };
static inline uint pio_add_program(PIO pio, const pio_program_t *prog) { (void)pio; (void)prog; return 0; }
static inline void pio_sm_put_blocking(PIO pio, uint sm, uint32_t data) { (void)pio; (void)sm; (void)data; }
static inline pio_sm_config pio_get_default_sm_config(void) { pio_sm_config c = {0,0,0,0}; return c; }
static inline void sm_config_set_sideset_pins(pio_sm_config *c, uint pin) { (void)c; (void)pin; }
static inline void sm_config_set_out_shift(pio_sm_config *c, bool shift_right, bool autopull, uint thresh) { (void)c; (void)shift_right; (void)autopull; (void)thresh; }
static inline void sm_config_set_fifo_join(pio_sm_config *c, int join) { (void)c; (void)join; }
static inline void pio_gpio_init(PIO pio, uint pin) { (void)pio; (void)pin; }
static inline void pio_sm_set_consecutive_pindirs(PIO pio, uint sm, uint base, uint count, bool out) { (void)pio; (void)sm; (void)base; (void)count; (void)out; }
static inline void pio_sm_set_clkdiv(PIO pio, uint sm, float div) { (void)pio; (void)sm; (void)div; }
static inline void pio_sm_init(PIO pio, uint sm, uint pc, const pio_sm_config *c) { (void)pio; (void)sm; (void)pc; (void)c; }
static inline void pio_sm_set_enabled(PIO pio, uint sm, bool en) { (void)pio; (void)sm; (void)en; }
#endif
