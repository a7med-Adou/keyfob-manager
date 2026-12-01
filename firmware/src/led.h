/*
 * led.h - WS2812 status LED patterns (GPIO16 on RP2350-USB-A).
 *
 * Status model follows the "LED status codes" idea documented for the
 * original device family (idle / processing / presence request / error).
 */
#ifndef KF_LED_H
#define KF_LED_H
#include <stdint.h>

typedef enum {
    LED_IDLE = 0,        /* dim green blip every 2 s (or steady if config says so) */
    LED_IDLE_STEADY,     /* steady dim green (config: LED steady, no blink) */
    LED_PROCESSING,      /* amber double blink */
    LED_PRESENCE,        /* solid blue while waiting for touch */
    LED_LOCKED,          /* red blip every 2 s */
    LED_ERROR,           /* red triple flash */
} led_status_t;

void led_init(void);
void led_set_status(led_status_t s);
led_status_t led_get_status(void);
void led_set_brightness(uint8_t level);   /* 0..15 */
void led_task(void);                      /* call from the main loop */
void led_error_flash(void);               /* one-shot error pattern */

#endif
