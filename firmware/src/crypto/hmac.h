/* hmac.h - HMAC over SHA-1 / SHA-256 (RFC 2104). */
#ifndef KF_HMAC_H
#define KF_HMAC_H
#include <stdint.h>
#include <stddef.h>
#include "sha1.h"
#include "sha256.h"

void hmac_sha256(const uint8_t *key, size_t keylen,
                 const uint8_t *msg, size_t msglen, uint8_t out[32]);
void hmac_sha1(const uint8_t *key, size_t keylen,
               const uint8_t *msg, size_t msglen, uint8_t out[20]);
#endif
