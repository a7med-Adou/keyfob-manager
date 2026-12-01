/*
 * proto.h - KeyFob vendor protocol (KFP v1) over the vendor HID interface.
 */
#ifndef KF_PROTO_H
#define KF_PROTO_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

void proto_init(void);

/* Feed one 64-byte OUT report (from the TinyUSB HID callback, interface 0). */
void proto_on_out_report(const uint8_t report[64]);

/* Main-loop pump: processes complete commands and streams responses.
 * Returns true while a response is being streamed. */
bool proto_task(void);

/* Re-apply the idle LED pattern from current config/state. */
void proto_apply_idle_led(void);

#endif
