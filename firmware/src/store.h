/*
 * store.h - persistent state in flash (two-bank scheme).
 *
 * Layout: last two 4 KiB sectors of the 2 MiB flash are used as banks A/B.
 * Each bank = header (magic, version, generation, length, crc32) + payload.
 * At boot the valid bank with the highest generation wins; on save the
 * inactive sector is erased, written, and becomes active. One sector erase per
 * config change (config changes are rare; typical flash endurance is fine).
 */
#ifndef KF_STORE_H
#define KF_STORE_H

#include <stdint.h>
#include <stdbool.h>
#include "keyfob_protocol.h"

typedef struct {
    uint8_t salt[16];
    uint8_t hash[32];       /* SHA256(salt || pin) iterated KFP_PIN_ITERS times */
    uint8_t retries_left;
    uint8_t locked;         /* 1 = PIN retry counter exhausted */
} kf_pin_record_t;

#define KFP_PIN_ITERS 2000u

typedef struct {
    uint32_t       magic_ok;      /* set to KF_STATE_MAGIC once initialized */
    kfp_config_t   config;
    kf_pin_record_t pin;
    kfp_slot_t     slots[KFP_SLOT_COUNT];
    kfp_oath_t     oath[KFP_OATH_MAX];
    uint8_t        oath_count;
    uint8_t        rfu[3];
} kf_state_t;

bool store_init(void);                 /* load valid bank or install defaults */
const kf_state_t *store_get(void);     /* current in-RAM state */
kf_state_t *store_edit(void);          /* mutable view; call store_commit() after */
bool store_commit(void);               /* persist current state to flash */
uint32_t store_records(void);          /* number of stored records (files) */
uint32_t store_used_bytes(void);       /* bytes of storage in use */

#endif
