/*
 * usb_descriptors.c - USB descriptors for the KeyFob composite device.
 *
 * Interface 0: vendor-defined HID (usage page 0xFF60, usage 0x61) - management.
 * Interface 1: HID keyboard (boot protocol) - OTP/static-password typing.
 *
 * VID/PID use a neutral test identity by default; override with
 * USB_VID/USB_PID cmake variables. Obtain a proper VID/PID before
 * distributing builds (the original vendor docs make the same point).
 */
#include "usb_descriptors.h"

#include "tusb.h"
#include "pico/unique_id.h"
#include "store.h"
#include <string.h>

#ifndef USB_VID
#define USB_VID 0x1234u         /* test VID - override in production */
#endif
#ifndef USB_PID
#define USB_PID 0x4001u         /* test PID - override in production */
#endif

#define USBD_VID ((uint16_t)USB_VID)
#define USBD_PID ((uint16_t)USB_PID)

/* ---- string index map ---- */
enum {
    STRID_LANGID = 0,
    STRID_MANUFACTURER,
    STRID_PRODUCT,
    STRID_SERIAL,
};

static const tusb_desc_device_t desc_device = {
    .bLength            = sizeof(tusb_desc_device_t),
    .bDescriptorType    = TUSB_DESC_DEVICE,
    .bcdUSB             = 0x0200,
    .bDeviceClass       = 0x00,
    .bDeviceSubClass    = 0x00,
    .bDeviceProtocol    = 0x00,
    .bMaxPacketSize0    = CFG_TUD_ENDPOINT0_SIZE,

    .idVendor           = USBD_VID,
    .idProduct          = USBD_PID,
    .bcdDevice          = 0x0100,

    .iManufacturer      = STRID_MANUFACTURER,
    .iProduct           = STRID_PRODUCT,
    .iSerialNumber      = STRID_SERIAL,

    .bNumConfigurations = 0x01
};

/* ---- HID report descriptors ---- */
/* vendor: 64-byte generic in/out under usage page 0xFF60 */
static const uint8_t desc_hid_vendor_report[] = {
    0x06, 0x60, 0xFF,        /* usage page (vendor defined 0xFF60)  */
    0x09, 0x61,              /* usage (0x61)                        */
    0xA1, 0x01,              /* collection (application)            */
    0x09, 0x62,              /*   usage (0x62, in report)           */
    0x15, 0x00,              /*   logical min 0                     */
    0x26, 0xFF, 0x00,        /*   logical max 255                   */
    0x75, 0x08,              /*   report size 8                     */
    0x95, 0x40,              /*   report count 64                   */
    0x81, 0x02,              /*   input (data, variable, absolute)  */
    0x09, 0x63,              /*   usage (0x63, out report)          */
    0x15, 0x00,
    0x26, 0xFF, 0x00,
    0x75, 0x08,
    0x95, 0x40,
    0x91, 0x02,              /*   output (data, variable, absolute) */
    0xC0                     /* end collection                      */
};

static const uint8_t desc_hid_keyboard_report[] = {
    TUD_HID_REPORT_DESC_KEYBOARD(HID_REPORT_ID(1))
};

/* ---- configuration descriptor ---- */
enum {
    ITF_NUM_VENDOR = 0,
    ITF_NUM_KEYBOARD,
    ITF_NUM_TOTAL
};
enum {
    EPNUM_VENDOR_OUT = 0x01,
    EPNUM_VENDOR_IN  = 0x81,
    EPNUM_KEYBOARD_IN = 0x82,
};

#define CONFIG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + TUD_HID_INOUT_DESC_LEN + TUD_HID_DESC_LEN)

static const uint8_t desc_configuration[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL, 0, CONFIG_TOTAL_LEN,
                          0x00, 100),
    /* vendor interface: bidirectional (OUT commands, IN responses) */
    TUD_HID_INOUT_DESCRIPTOR(ITF_NUM_VENDOR, 0, HID_ITF_PROTOCOL_NONE,
                             sizeof(desc_hid_vendor_report),
                             EPNUM_VENDOR_OUT, EPNUM_VENDOR_IN,
                             CFG_TUD_HID_EP_BUFSIZE, 1),
    /* keyboard interface: IN only (typing OTPs) */
    TUD_HID_DESCRIPTOR(ITF_NUM_KEYBOARD, 0, HID_ITF_PROTOCOL_KEYBOARD,
                       sizeof(desc_hid_keyboard_report),
                       EPNUM_KEYBOARD_IN, 16, 1),
};

/* ---- speed-independent descriptor hooks ---- */
uint8_t const *tud_descriptor_device_cb(void) {
    return (uint8_t const *)&desc_device;
}

uint8_t const *tud_hid_descriptor_report_cb(uint8_t itf) {
    if (itf == ITF_NUM_VENDOR) return desc_hid_vendor_report;
    return desc_hid_keyboard_report;
}

uint8_t const *tud_descriptor_configuration_cb(uint8_t index) {
    (void)index;
    return desc_configuration;
}

static char const *string_ids[] = {
    [STRID_LANGID]     = NULL,                  /* handled below */
    [STRID_MANUFACTURER] = "KeyFob Project",
    [STRID_PRODUCT]    = NULL,                  /* filled from device name */
    [STRID_SERIAL]     = NULL,                  /* filled from flash id    */
};

static uint16_t utf16_from_ascii(char const *ascii, uint16_t *buf, uint16_t maxlen) {
    uint16_t n = 0;
    while (*ascii && n < (maxlen - 2u) / 2u) {
        buf[1 + n] = (uint8_t)(*ascii++);
        n++;
    }
    buf[0] = (uint16_t)(0x0300 | (n + 1u) * 2u);
    return (uint16_t)(2u + 2u * n);
}

static uint16_t serial_string(uint16_t *buf) {
    char id[2 * PICO_UNIQUE_BOARD_ID_SIZE_BYTES + 1];
    pico_get_unique_board_id_string(id, sizeof(id));
    /* descriptor holds only the first 16 hex chars, as in the protocol spec */
    id[16] = '\0';
    return utf16_from_ascii(id, buf, 32 + 2);
}

uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
    (void)langid;
    static uint16_t desc_str[32 + 1];

    switch (index) {
    case STRID_LANGID:
        desc_str[1] = 0x0409; /* English (US) */
        desc_str[0] = 0x0304;
        return desc_str;
    case STRID_MANUFACTURER:
        utf16_from_ascii(string_ids[STRID_MANUFACTURER], desc_str, sizeof(desc_str));
        return desc_str;
    case STRID_PRODUCT: {
        const kf_state_t *st = store_get();
        utf16_from_ascii(st->config.name[0] ? st->config.name : "KeyFob",
                         desc_str, sizeof(desc_str));
        return desc_str;
    }
    case STRID_SERIAL:
        serial_string(desc_str);
        return desc_str;
    default:
        return NULL;
    }
}
