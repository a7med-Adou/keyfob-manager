/*
 * main.c - KeyFob firmware entry point.
 *
 * Target: Waveshare RP2350-USB-A (RP2350A, 2 MB flash) with the Pico SDK.
 * USB: composite HID - vendor management interface + boot keyboard.
 *
 * Main loop: TinyUSB task -> protocol pump/typing -> LED patterns.
 */
#include <stdio.h>

#include "pico/stdlib.h"
#include "tusb.h"

#include "store.h"
#include "proto.h"
#include "led.h"
#include "presence.h"
#include "typing.h"

static void usb_tick(void) {
    tud_task();
    led_task();
}

int main(void) {
    store_init();
    led_init();
    presence_init();
    typing_init();
    proto_init();

    presence_set_tick(usb_tick);

    tusb_rhport_init_t dev_init = {
        .role  = TUSB_ROLE_DEVICE,
        .speed = TUSB_SPEED_AUTO
    };
    tusb_init(0, &dev_init);

    static bool typing_was_busy = false;
    for (;;) {
        usb_tick();
        (void)proto_task();
        bool typing_busy = typing_task();
        if (typing_was_busy && !typing_busy) {
            proto_apply_idle_led();   /* typing finished: back to idle LED */
        }
        typing_was_busy = typing_busy;
        tight_loop_contents();
    }
    return 0;
}

/* ---- TinyUSB callbacks ---------------------------------------------------- */

/* OUT report on the vendor interface */
void tud_hid_set_report_cb(uint8_t itf, uint8_t report_id,
                           hid_report_type_t report_type,
                           uint8_t const *buffer, uint16_t bufsize) {
    (void)report_id;
    (void)report_type;
    if (itf == 0 && buffer && bufsize == 64) {
        proto_on_out_report(buffer);
    }
}

/* GET_REPORT: not used; the protocol is asynchronous via IN reports */
uint16_t tud_hid_get_report_cb(uint8_t itf, uint8_t report_id,
                               hid_report_type_t report_type,
                               uint8_t *buffer, uint16_t reqlen) {
    (void)itf;
    (void)report_id;
    (void)report_type;
    (void)buffer;
    (void)reqlen;
    return 0;
}
