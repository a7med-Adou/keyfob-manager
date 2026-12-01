/* sha1.h - SHA-1 (FIPS 180-4), self-contained. Legacy OTP use only. */
#ifndef KF_SHA1_H
#define KF_SHA1_H
#include <stdint.h>
#include <stddef.h>

typedef struct {
    uint32_t h[5];
    uint64_t len;
    uint8_t  buf[64];
    size_t   buflen;
} sha1_ctx;

void sha1_init(sha1_ctx *ctx);
void sha1_update(sha1_ctx *ctx, const void *data, size_t len);
void sha1_final(sha1_ctx *ctx, uint8_t out[20]);
void sha1_once(const void *data, size_t len, uint8_t out[20]);
#endif
