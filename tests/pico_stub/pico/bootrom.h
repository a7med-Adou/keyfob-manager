#ifndef PICO_BOOTROM_H
#define PICO_BOOTROM_H
#include <stdint.h>
#define REBOOT2_FLAG_REBOOT_TO_BOOTSEL 0x0001
static inline void rom_reboot(uint32_t flags, uint32_t delay_ms, uint32_t p0, uint32_t p1) {
    (void)flags; (void)delay_ms; (void)p0; (void)p1;
}
#endif
