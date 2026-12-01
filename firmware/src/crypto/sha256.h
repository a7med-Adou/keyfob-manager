/* sha256.h - SHA-256 (FIPS 180-4), self-contained. */
#ifndef KF_SHA256_H
#define KF_SHA256_H
#include <stdint.h>
#include <stddef.h>

typedef struct {
    uint32_t h[8];
    uint64_t len;      /* total bytes processed */
    uint8_t  buf[64];
    size_t   buflen;
} sha256_ctx;

void sha256_init(sha256_ctx *ctx);
void sha256_update(sha256_ctx *ctx, const void *data, size_t len);
void sha256_final(sha256_ctx *ctx, uint8_t out[32]);
void sha256_once(const void *data, size_t len, uint8_t out[32]);
#endif
