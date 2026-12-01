/*
 * typing.h - typing of static passwords / HOTP codes through the USB
 * keyboard interface (interface 1).
 */
#ifndef KF_TYPING_H
#define KF_TYPING_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* Initialize keyboard state machine. */
void typing_init(void);

/* Queue a string (printable ASCII) or an OTP digit code for typing.
 * Returns false if the keyboard interface is busy. */
bool typing_queue_text(const char *text);

/* Pump the state machine; call from the main loop. Returns true while busy. */
bool typing_task(void);

#endif
