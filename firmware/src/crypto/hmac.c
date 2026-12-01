/*
 * hmac.c - HMAC (RFC 2104) over SHA-1 and SHA-256.
 */
#include "hmac.h"
#include <string.h>

/* --- HMAC-SHA256 ---------------------------------------------------------- */
void hmac_sha256(const uint8_t *key, size_t keylen,
                 const uint8_t *msg, size_t msglen,
                 uint8_t out[32]) {
    uint8_t k[64], ipad[64], opad[64], inner[32];
    sha256_ctx ctx;

    if (keylen > 64) {
        sha256_once(key, keylen, k);       /* long keys are hashed first */
        memset(k + 32, 0, 32);
    } else {
        memset(k, 0, sizeof(k));
        memcpy(k, key, keylen);
    }
    for (int i = 0; i < 64; i++) {
        ipad[i] = k[i] ^ 0x36;
        opad[i] = k[i] ^ 0x5c;
    }
    sha256_init(&ctx);
    sha256_update(&ctx, ipad, 64);
    sha256_update(&ctx, msg, msglen);
    sha256_final(&ctx, inner);

    sha256_init(&ctx);
    sha256_update(&ctx, opad, 64);
    sha256_update(&ctx, inner, 32);
    sha256_final(&ctx, out);
}

/* --- HMAC-SHA1 ------------------------------------------------------------ */
void hmac_sha1(const uint8_t *key, size_t keylen,
               const uint8_t *msg, size_t msglen,
               uint8_t out[20]) {
    uint8_t k[64], ipad[64], opad[64], inner[20];
    sha1_ctx ctx;

    if (keylen > 64) {
        sha1_once(key, keylen, k);
        memset(k + 20, 0, 44);
    } else {
        memset(k, 0, sizeof(k));
        memcpy(k, key, keylen);
    }
    for (int i = 0; i < 64; i++) {
        ipad[i] = k[i] ^ 0x36;
        opad[i] = k[i] ^ 0x5c;
    }
    sha1_init(&ctx);
    sha1_update(&ctx, ipad, 64);
    sha1_update(&ctx, msg, msglen);
    sha1_final(&ctx, inner);

    sha1_init(&ctx);
    sha1_update(&ctx, opad, 64);
    sha1_update(&ctx, inner, 20);
    sha1_final(&ctx, out);
}
