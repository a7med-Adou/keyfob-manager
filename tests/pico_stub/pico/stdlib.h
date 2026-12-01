/*
 * Stub headers used ONLY for host-side syntax checking of the firmware
 * (tests/check_firmware.sh). They mimic the small slice of the Pico SDK and
 * TinyUSB API the firmware uses. They do NOT validate SDK signatures.
 */
#ifndef PICO_STDLIB_H
#define PICO_STDLIB_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

typedef uint64_t absolute_time_t;
static inline absolute_time_t get_absolute_time(void) { return 0; }
static inline uint32_t to_ms_since_boot(absolute_time_t t) { return (uint32_t)t; }
static inline void sleep_ms(uint32_t ms) { (void)ms; }
static inline void tight_loop_contents(void) {}
#endif
