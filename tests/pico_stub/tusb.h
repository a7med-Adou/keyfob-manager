/* Stub TinyUSB header for host-side syntax checking only (tests/check_firmware.sh). */
#ifndef STUB_TUSB_H
#define STUB_TUSB_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "tusb_config.h"

/* --- common types --- */
enum { TUSB_DESC_DEVICE = 0x01, TUSB_DESC_CONFIGURATION = 0x02, TUSB_DESC_STRING = 0x03 };
enum { OPT_OS_PICO = 1, OPT_MCU_RP2040 = 2 };
enum { TUSB_ROLE_DEVICE = 1, TUSB_ROLE_HOST = 2 };
enum { TUSB_SPEED_AUTO = 0, TUSB_SPEED_FULL = 1, TUSB_SPEED_LOW = 2 };
enum { HID_ITF_PROTOCOL_NONE = 0, HID_ITF_PROTOCOL_KEYBOARD = 1, HID_ITF_PROTOCOL_MOUSE = 2 };

typedef struct __attribute__((packed)) {
    uint8_t  bLength;
    uint8_t  bDescriptorType;
    uint16_t bcdUSB;
    uint8_t  bDeviceClass;
    uint8_t  bDeviceSubClass;
    uint8_t  bDeviceProtocol;
    uint8_t  bMaxPacketSize0;
    uint16_t idVendor;
    uint16_t idProduct;
    uint16_t bcdDevice;
    uint8_t  iManufacturer;
    uint8_t  iProduct;
    uint8_t  iSerialNumber;
    uint8_t  bNumConfigurations;
} tusb_desc_device_t;

typedef struct {
    uint8_t role;
    uint8_t speed;
} tusb_rhport_init_t;

typedef enum { HID_REPORT_TYPE_INVALID = 0, HID_REPORT_TYPE_INPUT,
               HID_REPORT_TYPE_OUTPUT, HID_REPORT_TYPE_FEATURE } hid_report_type_t;

/* --- functions --- */
static inline void tusb_init(uint8_t rhport, const tusb_rhport_init_t *init) { (void)rhport; (void)init; }
static inline void tud_task(void) {}
static inline bool tud_hid_n_ready(uint8_t itf) { (void)itf; return true; }
static inline bool tud_hid_n_report(uint8_t itf, uint8_t id, const void *data, uint16_t len) {
    (void)itf; (void)id; (void)data; (void)len; return true;
}
static inline bool tud_hid_n_keyboard_report(uint8_t itf, uint8_t id, uint8_t mod,
                                             const void *keys) {
    (void)itf; (void)id; (void)mod; (void)keys; return true;
}

/* --- descriptor lengths --- */
#define TUD_CONFIG_DESC_LEN 9
#define TUD_HID_DESC_LEN    9
#define TUD_HID_INOUT_DESC_LEN (9 + 9 + 7 + 7)   /* config + HID + 2 EPs */

#define CFG_TUD_ENDPOINT0_SIZE 64

/* --- descriptor macro placeholders (syntax check only, not real bytes) --- */
#define TUD_CONFIG_DESCRIPTOR(cfg, itfs, stridx, total_len, attr, power_ma) \
    0x09, TUSB_DESC_CONFIGURATION, ((total_len) & 0xFF), (((total_len) >> 8) & 0xFF), \
    (itfs), (cfg), (stridx), (attr), ((power_ma) + 0x40)

/* IN-only HID descriptor (matches the real 7-argument TinyUSB macro) */
#define TUD_HID_DESCRIPTOR(itf, stridx, protocol, report_desc_len, epin, bufsize, interval) \
    0x09, 0x04, (itf), 0x00, 0x01, 0x03, (protocol), (stridx), \
    0x09, 0x21, 0x11, 0x01, 0x00, 0x01, 0x22, ((report_desc_len) & 0xFF), (((report_desc_len) >> 8) & 0xFF), \
    0x07, 0x05, (epin), 0x81, ((bufsize) & 0xFF), (((bufsize) >> 8) & 0xFF), (interval)

#define HID_REPORT_DESC_ID(id) 0x85, (id)
#define HID_REPORT_ID(id)      0x85, (id)

#define TUD_HID_INOUT_DESCRIPTOR(itf, stridx, protocol, report_desc_len, epout, epin, bufsize, interval) \
    0x09, 0x04, (itf), 0x00, 0x02, 0x03, 0x00, (stridx), \
    0x09, 0x21, 0x11, 0x01, 0x00, 0x01, 0x22, ((report_desc_len) & 0xFF), (((report_desc_len) >> 8) & 0xFF), \
    0x07, 0x05, (epout), 0x02, ((bufsize) & 0xFF), (((bufsize) >> 8) & 0xFF), (interval), \
    0x07, 0x05, (epin), 0x02, ((bufsize) & 0xFF), (((bufsize) >> 8) & 0xFF), (interval)

#define TUD_HID_REPORT_DESC_KEYBOARD(...) \
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x01, 0x05, 0x07, \
    0x19, 0xE0, 0x29, 0xE7, 0x95, 0x08, 0x75, 0x01, 0x25, 0x01, \
    0x81, 0x02, 0x95, 0x01, 0x75, 0x08, 0x81, 0x01, 0x95, 0x06, \
    0x75, 0x08, 0x15, 0x00, 0x25, 0x65, 0x05, 0x07, 0x19, 0x00, \
    0x29, 0x65, 0x81, 0x00, 0xC0, ##__VA_ARGS__

#endif
