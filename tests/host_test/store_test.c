/*
 * store_test.c - host-side tests for the flash persistence logic (store.c).
 *
 * Built with -DKF_HOST_TEST so the stub hardware/flash.h emulates the 2 MiB
 * flash as a RAM array (tests/pico_stub/hardware/flash.h); the real store.c
 * source is compiled and exercised unmodified.
 *
 * Covers:
 *  - protocol struct sizes (guard the constants shared with app.js/keyfobctl.py)
 *  - blank device installs defaults and writes exactly one valid bank
 *  - commits alternate banks and generations increase
 *  - after "reboot", the newest valid generation wins (regression test for
 *    the store_init bank-selection bug)
 *  - a corrupted newest bank falls back to the older valid one, and the next
 *    commit self-heals the corrupted bank
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

#include "store.h"
#include "hardware/flash.h"   /* KF_HOST_TEST stub: kf_test_flash, KF_TEST_FLASH_SIZE */

/* emulated flash array (declared extern in the stub header) */
uint8_t kf_test_flash[KF_TEST_FLASH_SIZE];

/* mirror of the private store_header_t in store.c */
typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint16_t version;
    uint16_t bank;
    uint32_t generation;
    uint32_t length;
    uint32_t crc32;
} test_header_t;

#define TEST_STORE_OFFSET (2u * 1024u * 1024u - 2u * 4096u)
#define STORE_MAGIC_MIRROR 0x4B463142u   /* "KF1B" */
#define BANK_PTR(b) (kf_test_flash + TEST_STORE_OFFSET + (uint32_t)(b) * 4096u)

static int failures;
static int checks;

static void check(bool cond, const char *what) {
    checks++;
    if (cond) printf("ok   %s\n", what);
    else { printf("FAIL %s\n", what); failures++; }
}

static bool bank_valid(int bank, uint32_t *generation) {
    const test_header_t *h = (const test_header_t *)BANK_PTR(bank);
    if (h->magic != STORE_MAGIC_MIRROR || h->version != 1) return false;
    if (generation) *generation = h->generation;
    return true;
}

static uint32_t newest_generation(void) {
    uint32_t ga = 0, gb = 0;
    bool a = bank_valid(0, &ga), b = bank_valid(1, &gb);
    if (!a && !b) return 0;
    if (!a) return gb;
    if (!b) return ga;
    return ga > gb ? ga : gb;
}

static void corrupt_newest_bank(void) {
    uint32_t ga = 0, gb = 0;
    bool a = bank_valid(0, &ga), b = bank_valid(1, &gb);
    int bank = (a && (!b || ga >= gb)) ? 0 : 1;
    BANK_PTR(bank)[20 + 100] ^= 0x5A;   /* flip a payload byte: CRC must fail */
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);

    /* --- protocol layout constants shared with the host apps --- */
    check(KFP_CONFIG_SIZE == 40, "KFP_CONFIG_SIZE == 40");
    check(KFP_SLOT_SIZE == 73, "KFP_SLOT_SIZE == 73");
    check(KFP_OATH_SIZE == 109, "KFP_OATH_SIZE == 109");
    check(20 + sizeof(kf_state_t) <= 4096, "state fits in one 4 KiB bank");

    /* --- blank device --- */
    memset(kf_test_flash, 0xFF, sizeof(kf_test_flash));
    check(store_init(), "store_init on blank flash");
    check(strcmp(store_get()->config.name, "KeyFob") == 0, "defaults installed");
    check(bank_valid(0, NULL) || bank_valid(1, NULL), "a valid bank was written");
    check(!(bank_valid(0, NULL) && bank_valid(1, NULL)), "exactly one bank on first boot");

    /* --- commits alternate banks, newest generation wins after reboot --- */
    strcpy(store_edit()->config.name, "first");
    check(store_commit(), "commit #1 (first)");
    strcpy(store_edit()->config.name, "second");
    check(store_commit(), "commit #2 (second)");
    uint32_t gen_after_2 = newest_generation();

    check(store_init(), "store_init with two valid banks");
    check(strcmp(store_get()->config.name, "second") == 0,
          "newest generation wins (bank B newer)");

    strcpy(store_edit()->config.name, "third");
    check(store_commit(), "commit #3 (third)");
    check(newest_generation() > gen_after_2, "generation increases on every commit");

    check(store_init(), "store_init again (bank A now newest)");
    check(strcmp(store_get()->config.name, "third") == 0,
          "newest generation wins (bank A newer) - regression");

    /* --- corrupted newest bank falls back to the older one --- */
    corrupt_newest_bank();
    check(store_init(), "store_init with corrupted newest bank");
    check(strcmp(store_get()->config.name, "second") == 0,
          "fell back to the older valid bank");

    /* --- next commit self-heals the corrupted bank --- */
    strcpy(store_edit()->config.name, "recovered");
    check(store_commit(), "commit after fallback");
    check(store_init(), "store_init after self-heal commit");
    check(strcmp(store_get()->config.name, "recovered") == 0,
          "self-healed state survives reboot");

    printf("\n%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
