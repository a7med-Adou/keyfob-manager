/*
 * led.c - WS2812 status LED on GPIO16 (see docs/hardware.md).
 */
#include "led.h"
#include "ws2812.pio.h"
#include "ws2812_init.h"

#include "pico/stdlib.h"
#include "hardware/pio.h"
#include <string.h>

#define LED_GPIO 16
#define WS2812_FREQ 800000

static PIO          s_pio = pio0;
static uint         s_sm = 0;
static led_status_t s_status = LED_IDLE;
static uint8_t      s_brightness = 6;   /* 0..15 */
static uint32_t     s_phase_ms;
static bool         s_one_shot_error;

static void put_pixel(uint8_t r, uint8_t g, uint8_t b) {
    if (s_brightness == 0) { r = g = b = 0; }
    /* brightness 1..15 -> ~17..255 */
    uint32_t lum = (uint32_t)(s_brightness) * 17;
    uint32_t R = ((uint32_t)r * lum) >> 8;
    uint32_t G = ((uint32_t)g * lum) >> 8;
    uint32_t B = ((uint32_t)b * lum) >> 8;
    pio_sm_put_blocking(s_pio, s_sm, ((G << 16) | (R << 8) | B) << 8u);
}

void led_init(void) {
    uint offset = pio_add_program(s_pio, &ws2812_program);
    ws2812_program_init(s_pio, s_sm, offset, LED_GPIO, WS2812_FREQ, true);
    put_pixel(0, 0, 0);
}

void led_set_status(led_status_t s) {
    if (s != LED_ERROR) s_one_shot_error = false;
    s_status = s;
    s_phase_ms = 0;
}

led_status_t led_get_status(void) { return s_status; }

void led_set_brightness(uint8_t level) {
    if (level > 15) level = 15;
    s_brightness = level;
}

void led_error_flash(void) {
    s_one_shot_error = true;
    s_phase_ms = 0;
}

/* pattern table, called freely from the main loop; internally paced to 20 ms */
void led_task(void) {
    static uint32_t last_ms = 0;
    static uint32_t acc_us = 0;
    uint32_t now = to_ms_since_boot(get_absolute_time());
    uint32_t delta_ms = now - last_ms;
    last_ms = now;
    acc_us += delta_ms * 1000u;
    if (acc_us < 20000u) return;
    acc_us = 0;
    s_phase_ms += 20;

    if (s_one_shot_error) {
        /* red triple flash over 900 ms, then resume the standing status */
        uint32_t t = s_phase_ms % 300;
        put_pixel(t < 120 ? 255 : 0, 0, 0);
        if (s_phase_ms >= 900) s_one_shot_error = false;
        return;
    }

    switch (s_status) {
    case LED_IDLE:
        /* green blip: on 60 ms every 2000 ms */
        if ((s_phase_ms % 2000) < 60) put_pixel(0, 120, 0);
        else                          put_pixel(0, 0, 0);
        break;
    case LED_IDLE_STEADY:
        put_pixel(0, 90, 0);
        break;
    case LED_PROCESSING:
        /* amber double blink each 800 ms */
        if ((s_phase_ms % 800) < 100 ||
            ((s_phase_ms % 800) >= 200 && (s_phase_ms % 800) < 300))
            put_pixel(200, 120, 0);
        else
            put_pixel(0, 0, 0);
        break;
    case LED_PRESENCE:
        put_pixel(0, 0, 255);
        break;
    case LED_LOCKED:
        if ((s_phase_ms % 2000) < 60) put_pixel(150, 0, 0);
        else                          put_pixel(0, 0, 0);
        break;
    case LED_ERROR:                     /* handled by the one-shot above */
        put_pixel(0, 0, 0);
        break;
    }
}
