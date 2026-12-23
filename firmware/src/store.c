/*
 * store.c - two-bank flash persistence for KeyFob.
 *
 * Target: RP2350 with 2 MiB QSPI flash (Waveshare RP2350-USB-A).
 * Storage region: 0x101FE000..0x101FFFFF (last 8 KiB).
 */
#include "store.h"
#include "crypto/sha256.h"

#include "pico/stdlib.h"
#include "hardware/flash.h"
#include "hardware/sync.h"
#include <string.h>
#include <stddef.h>
#include <assert.h>

#define STORE_MAGIC      0x4B463142u   /* "KF1B" */
#define STORE_VERSION    0x0001u
#define STORE_BANK_SIZE  4096u

#define STORE_FLASH_OFFSET  (2u * 1024u * 1024u - 2u * STORE_BANK_SIZE)
#define STORE_BASE  (XIP_BASE + STORE_FLASH_OFFSET)
#define BANK_A(off) ((const uint8_t *)(uintptr_t)(STORE_BASE + (uintptr_t)(off) * STORE_BANK_SIZE))

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint16_t version;
    uint16_t bank;
    uint32_t generation;
    uint32_t length;
    uint32_t crc32;
    /* payload (kf_state_t) follows */
} store_header_t;

#define HEADER_SIZE  (sizeof(store_header_t))
static_assert(HEADER_SIZE + sizeof(kf_state_t) <= STORE_BANK_SIZE,
              "state does not fit in a 4 KiB bank");

static kf_state_t s_state;
static uint32_t   s_generation;
static int        s_active_bank = -1;   /* 0 = A, 1 = B, -1 = none */

/* --- CRC32 (Ethernet polynomial, no reflection, init/final xor 0) --------- */
static uint32_t crc32_calc(const uint8_t *data, size_t len) {
    uint32_t crc = 0;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint32_t)data[i] << 24;
        for (int b = 0; b < 8; b++) {
            crc = (crc & 0x80000000u) ? (crc << 1) ^ 0x04C11DB7u : (crc << 1);
        }
    }
    return crc;
}

/* --- defaults -------------------------------------------------------------- */
static void install_defaults(void) {
    memset(&s_state, 0, sizeof(s_state));
    s_state.magic_ok = STORE_MAGIC;
    strcpy(s_state.config.name, "KeyFob");
    s_state.config.led_brightness = 6;
    s_state.config.presence_timeout = 15;
    for (unsigned i = 0; i < KFP_SLOT_COUNT; i++) {
        s_state.slots[i].index = (uint8_t)i;
        s_state.slots[i].type = KFP_SLOT_EMPTY;
    }
    s_state.pin.retries_left = KFP_PIN_RETRIES;
    s_state.oath_count = 0;
}

/* --- bank io ---------------------------------------------------------------- */
/* Validate bank `bank` (header fields, payload CRC32, state magic) and fill
 * `hdr`. Does NOT touch the live state, so both banks can be inspected before
 * choosing the newest one. */
static bool bank_ok(int bank, store_header_t *hdr) {
    const uint8_t *base = BANK_A(bank);
    memcpy(hdr, base, HEADER_SIZE);
    if (hdr->magic != STORE_MAGIC || hdr->version != STORE_VERSION) return false;
    if (hdr->length != sizeof(kf_state_t)) return false;
    if (crc32_calc(base + HEADER_SIZE, hdr->length) != hdr->crc32) return false;
    uint32_t magic_ok;
    memcpy(&magic_ok, base + HEADER_SIZE + offsetof(kf_state_t, magic_ok),
           sizeof(magic_ok));
    return magic_ok == STORE_MAGIC;
}

/* Validate bank `bank` and, if valid, load it into the live state. */
static bool load_bank(int bank) {
    store_header_t hdr;
    if (!bank_ok(bank, &hdr)) return false;
    memcpy(&s_state, BANK_A(bank) + HEADER_SIZE, sizeof(s_state));
    s_generation = hdr.generation;
    return true;
}

bool store_init(void) {
    /* Inspect BOTH banks first, then load the valid one with the highest
     * generation. (Loading A then B unconditionally used to leave the older
     * bank's state live whenever bank A was newer.) */
    store_header_t ha, hb;
    bool a = bank_ok(0, &ha);
    bool b = bank_ok(1, &hb);
    int pick = -1;
    if (a && b)      pick = (hb.generation > ha.generation) ? 1 : 0;
    else if (a)      pick = 0;
    else if (b)      pick = 1;
    if (pick >= 0) {
        const store_header_t *h = pick ? &hb : &ha;
        memcpy(&s_state, BANK_A(pick) + HEADER_SIZE, sizeof(s_state));
        s_generation = h->generation;
        s_active_bank = pick;
    } else {
        install_defaults();
        s_generation = 1;
        s_active_bank = 0;
        store_commit();
    }
    return true;
}

const kf_state_t *store_get(void) { return &s_state; }
kf_state_t *store_edit(void)      { return &s_state; }

bool store_commit(void) {
    int target = (s_active_bank == 0) ? 1 : 0;
    /* Static, not stack: a 4 KiB stack buffer can overflow the default
     * Pico SDK stack, especially when commit happens inside a command
     * handler that already uses stack space. */
    static uint8_t buf[STORE_BANK_SIZE];
    uint32_t ints = save_and_disable_interrupts();
    memset(buf, 0xFF, sizeof(buf));
    store_header_t hdr = {
        .magic = STORE_MAGIC,
        .version = STORE_VERSION,
        .bank = (uint16_t)target,
        .generation = s_generation + 1,
        .length = (uint32_t)sizeof(kf_state_t),
        .crc32 = 0,
    };
    hdr.crc32 = crc32_calc((const uint8_t *)&s_state, sizeof(kf_state_t));
    memcpy(buf, &hdr, HEADER_SIZE);
    memcpy(buf + HEADER_SIZE, &s_state, sizeof(kf_state_t));

    flash_range_erase(STORE_FLASH_OFFSET + (uint32_t)target * STORE_BANK_SIZE,
                      STORE_BANK_SIZE);
    flash_range_program(STORE_FLASH_OFFSET + (uint32_t)target * STORE_BANK_SIZE,
                        buf, STORE_BANK_SIZE);
    restore_interrupts(ints);

    /* verify what we just wrote */
    if (!load_bank(target)) {
        return false;
    }
    s_active_bank = target;
    return true;
}

uint32_t store_records(void) {
    uint32_t n = 0;
    for (unsigned i = 0; i < KFP_SLOT_COUNT; i++) {
        if (s_state.slots[i].type != KFP_SLOT_EMPTY) n++;
    }
    return n + s_state.oath_count;
}

uint32_t store_used_bytes(void) {
    return (uint32_t)(HEADER_SIZE + sizeof(kf_state_t));
}
