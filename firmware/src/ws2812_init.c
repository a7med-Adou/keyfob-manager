/*
 * ws2812_program_init - glue expected by led.c; defined here so the .pio
 * program stays a single build-time generated artifact.
 *
 * The pioasm-generated header (ws2812.pio.h) provides:
 *   - ws2812_program (instructions + default config)
 * This function mirrors the standard SDK WS2812 example init.
 */
#include "ws2812.pio.h"
#include "hardware/pio.h"
#include "hardware/clocks.h"

void ws2812_program_init(PIO pio, uint sm, uint offset, uint pin,
                         float freq, bool rgbw) {
    (void)rgbw; /* GRB only */
    pio_sm_config c = ws2812_program_get_default_config(offset);
    sm_config_set_sideset_pins(&c, pin);
    sm_config_set_out_shift(&c, false, true, 24);
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    pio_gpio_init(pio, pin);
    pio_sm_set_consecutive_pindirs(pio, sm, pin, 1, true);
    pio_sm_set_clkdiv(pio, sm, (float)clock_get_hz(clk_sys) / (8.0f * freq));
    pio_sm_init(pio, sm, offset, &c);
    pio_sm_set_enabled(pio, sm, true);
}
