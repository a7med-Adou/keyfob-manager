/*
 * presence.h - physical presence contact.
 *
 * The RP2350-USB-A BOOT button sits on the flash QSPI_SS line and is not
 * readable at runtime, so presence is a touch contact: bridge the GP8 pad to
 * GND (GP8 has an internal pull-up). See docs/hardware.md.
 */
#ifndef KF_PRESENCE_H
#define KF_PRESENCE_H
#include <stdint.h>
#include <stdbool.h>

void presence_init(void);
bool presence_raw(void);                       /* true while contact bridged */
/* Register a tick callback invoked ~every 5 ms while waiting (keeps the USB
 * stack and LED alive during a blocking touch wait). */
void presence_set_tick(void (*fn)(void));
/* Blocking wait up to timeout_ms. Returns true on touch, false on timeout.
 * Keep the LED in LED_PRESENCE while waiting. */
bool presence_wait(uint32_t timeout_ms);
#endif
