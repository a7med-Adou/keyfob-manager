/*
 * Stub hardware/flash.h for host-side checks (tests/check_firmware.sh).
 *
 * With -DKF_HOST_TEST the flash is emulated as a RAM array so the persistence
 * logic in firmware/src/store.c can be executed and tested on a PC (see
 * tests/host_test/store_test.c). Without it, the functions are no-ops and
 * XIP_BASE is the real RP2xxx mapping (syntax check only).
 */
#ifndef HARDWARE_FLASH_H
#define HARDWARE_FLASH_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>

#ifdef KF_HOST_TEST

#define KF_TEST_FLASH_SIZE (2u * 1024u * 1024u)   /* matches the 2 MiB target */
extern uint8_t kf_test_flash[KF_TEST_FLASH_SIZE];
#define XIP_BASE ((uintptr_t)kf_test_flash)

static inline void flash_range_erase(uint32_t off, size_t count) {
    memset(kf_test_flash + off, 0xFF, count);   /* erased flash reads 0xFF */
}
static inline void flash_range_program(uint32_t off, const uint8_t *data, size_t count) {
    memcpy(kf_test_flash + off, data, count);
}

#else

#define XIP_BASE 0x10000000u
static inline void flash_range_erase(uint32_t off, size_t count) { (void)off; (void)count; }
static inline void flash_range_program(uint32_t off, const uint8_t *data, size_t count) {
    (void)off; (void)data; (void)count;
}

#endif
#endif
