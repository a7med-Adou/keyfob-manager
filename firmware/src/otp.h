/* otp.h - HOTP (RFC 4226) / TOTP (RFC 6238). */
#ifndef KF_OTP_H
#define KF_OTP_H
#include <stdint.h>
#include <stddef.h>
#include "keyfob_protocol.h"

/* Writes `digits` ASCII digits + NUL into out (outlen >= digits+1).
 * Returns number of digits written, or -1 on bad arguments. */
int hotp(const uint8_t *key, size_t keylen, uint8_t algo,
         uint64_t counter, uint8_t digits, char *out, size_t outlen);

/* TOTP over unix_time (seconds). period defaults to 30 when 0. */
int totp(const uint8_t *key, size_t keylen, uint8_t algo,
         uint64_t unix_time, uint8_t period, uint8_t digits,
         char *out, size_t outlen);
#endif
