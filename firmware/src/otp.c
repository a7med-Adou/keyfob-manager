/*
 * otp.c - HOTP (RFC 4226) and TOTP (RFC 6238).
 */
#include "otp.h"
#include "crypto/hmac.h"
#include <string.h>

static uint32_t dynamic_truncate(const uint8_t *mac, size_t maclen) {
    uint8_t off = mac[maclen - 1] & 0x0F;
    uint32_t bin = ((uint32_t)mac[off] << 24) | ((uint32_t)mac[off + 1] << 16) |
                   ((uint32_t)mac[off + 2] << 8) | (uint32_t)mac[off + 3];
    return bin & 0x7FFFFFFFu;
}

int hotp(const uint8_t *key, size_t keylen, uint8_t algo,
         uint64_t counter, uint8_t digits, char *out, size_t outlen) {
    uint8_t msg[8], mac[32];
    uint32_t bin;
    size_t maclen;

    if (!key || keylen == 0 || digits < 6 || digits > 8 ||
        outlen < (size_t)digits + 1) {
        return -1;
    }
    for (int i = 0; i < 8; i++) {
        msg[i] = (uint8_t)(counter >> (56 - i * 8));
    }
    if (algo == KFP_ALGO_SHA256) {
        hmac_sha256(key, keylen, msg, 8, mac);
        maclen = 32;
    } else {
        hmac_sha1(key, keylen, msg, 8, mac);
        maclen = 20;
    }
    bin = dynamic_truncate(mac, maclen);
    uint32_t mod = 1;
    for (uint8_t i = 0; i < digits; i++) mod *= 10;
    uint32_t code = bin % mod;
    for (int i = (int)digits - 1; i >= 0; i--) {
        out[i] = (char)('0' + (code % 10));
        code /= 10;
    }
    out[digits] = '\0';
    return (int)digits;
}

int totp(const uint8_t *key, size_t keylen, uint8_t algo,
         uint64_t unix_time, uint8_t period, uint8_t digits,
         char *out, size_t outlen) {
    if (period == 0) period = 30;
    return hotp(key, keylen, algo, unix_time / period, digits, out, outlen);
}
