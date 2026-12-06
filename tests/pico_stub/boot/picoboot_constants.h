#ifndef STUB_BOOT_PICOBOOT_CONSTANTS_H
#define STUB_BOOT_PICOBOOT_CONSTANTS_H

#include <stdint.h>

/* Mirrors the real SDK's boot/picoboot_constants.h reboot-type values. */
#define REBOOT2_FLAG_REBOOT_TYPE_NORMAL   0x0000u
#define REBOOT2_FLAG_REBOOT_TYPE_BOOTSEL  0x0002u

#define REBOOT2_FLAG_NO_FAIL_ON_ENUM_RESET 0x0100u

#endif
