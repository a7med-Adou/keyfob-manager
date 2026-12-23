/*
 * host_test/main.c - host-side tests for the shared crypto and OTP code.
 *
 * These are the exact source files the firmware uses (firmware/src/crypto/...
 * firmware/src/otp.c), compiled for the host to validate the math before any
 * hardware is involved.
 *
 * Vectors:
 *  - SHA-256:  NIST FIPS 180-4 examples ("abc", empty, two-block message)
 *  - SHA-1:    RFC 3174 / FIPS 180-4 ("abc", empty)
 *  - HMAC-SHA256: RFC 4231 test case 1 and 2
 *  - HMAC-SHA1:   RFC 2202 test case 1 and 2
 *  - HOTP:        RFC 4226 Appendix D (10 codes)
 *  - TOTP:        RFC 6238 Appendix B (SHA-1, 8 digits, T=59)
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "crypto/sha1.h"
#include "crypto/sha256.h"
#include "crypto/hmac.h"
#include "otp.h"

static int failures;
static int checks;

static void check_hex(const char *what, const uint8_t *got, size_t len,
                      const char *want_hex) {
    checks++;
    size_t wantlen = strlen(want_hex) / 2;
    if (len != wantlen) {
        printf("FAIL %s: length %zu != %zu\n", what, len, wantlen);
        failures++;
        return;
    }
    for (size_t i = 0; i < len; i++) {
        char buf[3] = { want_hex[i * 2], want_hex[i * 2 + 1], 0 };
        if ((uint8_t)strtoul(buf, NULL, 16) != got[i]) {
            printf("FAIL %s at byte %zu\n", what, i);
            failures++;
            return;
        }
    }
    printf("ok   %s\n", what);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    uint8_t out[64];
    char code[16];

    /* --- SHA-256 --- */
    sha256_once("abc", 3, out);
    check_hex("sha256(abc)", out, 32,
              "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    sha256_once("", 0, out);
    check_hex("sha256(empty)", out, 32,
              "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");

    sha256_once("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56, out);
    check_hex("sha256(56-byte)", out, 32,
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");

    /* streaming in odd-size chunks */
    {
        sha256_ctx ctx;
        sha256_init(&ctx);
        const char *msg = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
        sha256_update(&ctx, msg, 7);
        sha256_update(&ctx, msg + 7, 13);
        sha256_update(&ctx, msg + 20, 36);
        sha256_final(&ctx, out);
        check_hex("sha256(streamed)", out, 32,
                  "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    }

    /* --- SHA-256 in-place (PIN stretching relies on sha256_once(tmp,32,tmp)) --- */
    {
        uint8_t h1[32], h2[32], h3[32];
        sha256_once("abc", 3, h1);
        sha256_once(h1, 32, h2);            /* out-of-place reference */
        memcpy(h3, h1, 32);
        sha256_once(h3, 32, h3);            /* in-place */
        checks++;
        if (memcmp(h2, h3, 32) != 0) {
            printf("FAIL sha256 in-place\n");
            failures++;
        } else {
            printf("ok   sha256 in-place\n");
        }
    }

    /* --- SHA-1 --- */
    sha1_once("abc", 3, out);
    check_hex("sha1(abc)", out, 20, "a9993e364706816aba3e25717850c26c9cd0d89d");

    sha1_once("", 0, out);
    check_hex("sha1(empty)", out, 20, "da39a3ee5e6b4b0d3255bfef95601890afd80709");

    /* --- HMAC-SHA256 (RFC 4231) --- */
    {
        uint8_t key[20];
        memset(key, 0x0b, 20);
        hmac_sha256(key, 20, (const uint8_t *)"Hi There", 8, out);
        check_hex("hmac-sha256 tc1", out, 32,
                  "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7");
    }
    {
        const uint8_t key[] = "Jefe";
        hmac_sha256(key, 4, (const uint8_t *)"what do ya want for nothing?", 28, out);
        check_hex("hmac-sha256 tc2", out, 32,
                  "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
    }

    /* --- HMAC-SHA1 (RFC 2202) --- */
    {
        uint8_t key[20];
        memset(key, 0x0b, 20);
        hmac_sha1(key, 20, (const uint8_t *)"Hi There", 8, out);
        check_hex("hmac-sha1 tc1", out, 20, "b617318655057264e28bc0b6fb378c8ef146be00");
    }
    {
        const uint8_t key[] = "Jefe";
        hmac_sha1(key, 4, (const uint8_t *)"what do ya want for nothing?", 28, out);
        check_hex("hmac-sha1 tc2", out, 20, "effcdf6ae5eb2fa2d27416d5f184df9c259a7c79");
    }

    /* --- HOTP (RFC 4226, appendix D) --- */
    {
        static const char *want[10] = {
            "755224", "287082", "359152", "969429", "338314",
            "254676", "287922", "162583", "399871", "520489",
        };
        const char *secret = "12345678901234567890";
        for (uint64_t c = 0; c < 10; c++) {
            char name[32];
            snprintf(name, sizeof(name), "hotp counter %llu", (unsigned long long)c);
            checks++;
            if (hotp((const uint8_t *)secret, 20, KFP_ALGO_SHA1, c, 6,
                     code, sizeof(code)) != 6) {
                printf("FAIL %s: bad return\n", name);
                failures++;
                continue;
            }
            if (strcmp(code, want[c]) != 0) {
                printf("FAIL %s: got %s want %s\n", name, code, want[c]);
                failures++;
            } else {
                printf("ok   %s = %s\n", name, code);
            }
        }
    }

    /* --- TOTP (RFC 6238, SHA-1, 8 digits) --- */
    {
        const char *secret = "12345678901234567890";
        struct { uint64_t t; const char *code; } cases[] = {
            { 59, "94287082" },
            { 1111111109, "07081804" },
            { 1111111111, "14050471" },
            { 1234567890, "89005924" },
            { 2000000000, "69279037" },
            { 20000000000ULL, "65353130" },
        };
        for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            char name[40];
            snprintf(name, sizeof(name), "totp T=%llu",
                     (unsigned long long)cases[i].t);
            checks++;
            if (totp((const uint8_t *)secret, 20, KFP_ALGO_SHA1, cases[i].t,
                     30, 8, code, sizeof(code)) != 8 ||
                strcmp(code, cases[i].code) != 0) {
                printf("FAIL %s: got %s want %s\n", name, code, cases[i].code);
                failures++;
            } else {
                printf("ok   %s = %s\n", name, code);
            }
        }
    }

    /* --- TOTP SHA-256 cross-check against the RFC 6238 vector --- */
    {
        /* RFC 6238 SHA-256 test secret is the ASCII string
         * "12345678901234567890123456789012" (32 bytes). */
        const char *secret = "12345678901234567890123456789012";
        checks++;
        if (totp((const uint8_t *)secret, 32, KFP_ALGO_SHA256, 1111111109, 30, 8,
                 code, sizeof(code)) != 8 || strcmp(code, "68084774") != 0) {
            printf("FAIL totp sha256 T=1111111109: got %s want 68084774\n", code);
            failures++;
        } else {
            printf("ok   totp sha256 T=1111111109 = %s\n", code);
        }
    }

    printf("\n%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
