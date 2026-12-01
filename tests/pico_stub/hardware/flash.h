#ifndef HARDWARE_FLASH_H
#define HARDWARE_FLASH_H
#include <stdint.h>
#include <stddef.h>
#define XIP_BASE 0x10000000u
static inline void flash_range_erase(uint32_t off, size_t count) { (void)off; (void)count; }
static inline void flash_range_program(uint32_t off, const uint8_t *data, size_t count) { (void)off; (void)data; (void)count; }
#endif
