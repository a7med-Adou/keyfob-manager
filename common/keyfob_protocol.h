/*
 * keyfob_protocol.h - canonical definition of the KeyFob vendor protocol (KFP v1)
 *
 * Mirrored by webapp/app.js and host/keyfobctl.py. See docs/protocol.md.
 *
 * Copyright: this project is original clean-room work (see docs/findings.md).
 */
#ifndef KEYFOB_PROTOCOL_H
#define KEYFOB_PROTOCOL_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* --- transport ---------------------------------------------------------- */
#define KFP_REPORT_SIZE       64u
#define KFP_PAYLOAD_PER_REPORT  59u            /* 64 - 5 byte header */
#define KFP_CID_ANY           0xFFFFFFFFu
#define KFP_MAX_MESSAGE       2048u
#define KFP_SEQ_INIT          0x80u            /* bit7 = first report of message */

/* HID identifiers */
#define KFP_HID_USAGE_PAGE    0xFF60u
#define KFP_HID_USAGE         0x61u

/* --- commands ------------------------------------------------------------ */
enum {
    KFP_CMD_PING          = 0x01,
    KFP_CMD_INFO          = 0x02,
    KFP_CMD_MEMORY        = 0x03,
    KFP_CMD_REBOOT        = 0x04,
    KFP_CMD_REBOOT_BOOTSEL= 0x05,
    KFP_CMD_SET_TIME      = 0x06,
    KFP_CMD_GET_TIME      = 0x07,
    KFP_CMD_GET_CONFIG    = 0x08,
    KFP_CMD_SET_CONFIG    = 0x09,
    KFP_CMD_GET_STATE     = 0x0A,
    KFP_CMD_PIN_SET       = 0x0B,
    KFP_CMD_PIN_CHANGE    = 0x0C,
    KFP_CMD_PIN_VERIFY    = 0x0D,
    KFP_CMD_LOCK          = 0x0E,
    KFP_CMD_SLOT_GET      = 0x0F,
    KFP_CMD_SLOT_SET      = 0x10,
    KFP_CMD_SLOT_CLEAR    = 0x11,
    KFP_CMD_SLOT_TYPE     = 0x12,
    KFP_CMD_CHALRESP      = 0x13,
    KFP_CMD_OATH_LIST     = 0x14,
    KFP_CMD_OATH_ADD      = 0x15,
    KFP_CMD_OATH_DEL      = 0x16,
    KFP_CMD_OATH_CODE     = 0x17,
    KFP_CMD_FACTORY_RESET = 0x1A,
};

/* --- status codes --------------------------------------------------------- */
enum {
    KFP_OK                = 0x00,
    KFP_ERR_INVALID       = 0x01,
    KFP_ERR_LENGTH        = 0x02,
    KFP_ERR_PIN_REQUIRED  = 0x03,
    KFP_ERR_PIN_INVALID   = 0x04,
    KFP_ERR_PIN_EXISTS    = 0x05,
    KFP_ERR_NO_PIN        = 0x06,
    KFP_ERR_BUSY          = 0x07,
    KFP_ERR_TOUCH_TIMEOUT = 0x08,
    KFP_ERR_NO_SLOT       = 0x09,
    KFP_ERR_FULL          = 0x0A,
    KFP_ERR_STORAGE       = 0x0B,
    KFP_ERR_KEYBOARD      = 0x0C,
    KFP_ERR_INTERNAL      = 0x7F,
};

/* --- config --------------------------------------------------------------- */
#define KFP_CONFIG_PRESENT_BRIGHTNESS   0x01u
#define KFP_CONFIG_PRESENT_FLAGS        0x02u
#define KFP_CONFIG_PRESENT_TIMEOUT      0x04u
#define KFP_CONFIG_PRESENT_NAME         0x08u

#define KFP_FLAG_LED_STEADY             0x01u
#define KFP_FLAG_TYPING_NEEDS_TOUCH     0x02u
#define KFP_FLAG_KEYBOARD_ENABLED       0x04u  /* "Keyboard Interface" switch */

#define KFP_NAME_MAX                    32u

typedef struct __attribute__((packed)) {
    uint32_t present_mask;
    uint8_t  led_brightness;    /* 0..15 */
    uint8_t  flags;             /* KFP_FLAG_* */
    uint8_t  presence_timeout;  /* seconds, 1..60 */
    uint8_t  rfu;
    char     name[KFP_NAME_MAX]; /* NUL-terminated */
} kfp_config_t;

#define KFP_CONFIG_SIZE (sizeof(kfp_config_t))  /* 40 bytes */

/* --- slots ---------------------------------------------------------------- */
#define KFP_SLOT_COUNT      4u
#define KFP_SECRET_MAX      64u

enum {
    KFP_SLOT_EMPTY    = 0,
    KFP_SLOT_PASSWORD = 1,
    KFP_SLOT_HOTP     = 2,
    KFP_SLOT_CHALRESP = 3,
};

typedef struct __attribute__((packed)) {
    uint8_t  index;
    uint8_t  type;
    uint8_t  require_touch;
    uint8_t  rfu;
    uint32_t counter;               /* HOTP */
    uint8_t  secret_len;
    uint8_t  secret[KFP_SECRET_MAX];
} kfp_slot_t;

#define KFP_SLOT_SIZE (sizeof(kfp_slot_t)) /* 72 bytes */

/* --- oath ----------------------------------------------------------------- */
#define KFP_OATH_MAX        16u
#define KFP_OATH_LABEL_MAX  32u

enum {
    KFP_OATH_TOTP  = 0,
    KFP_OATH_HOTP  = 1,
};

enum {
    KFP_ALGO_SHA1   = 0,
    KFP_ALGO_SHA256 = 1,
};

typedef struct __attribute__((packed)) {
    char     label[KFP_OATH_LABEL_MAX];
    uint8_t  kind;
    uint8_t  algo;
    uint8_t  digits;
    uint8_t  period;
    uint64_t counter;
    uint8_t  secret_len;
    uint8_t  secret[KFP_SECRET_MAX];
} kfp_oath_t;

#define KFP_OATH_SIZE (sizeof(kfp_oath_t)) /* 112 bytes */

/* INFO flags */
#define KFP_INFO_FLAG_PIN_SET     0x01u

/* PIN policy */
#define KFP_PIN_MIN       4u
#define KFP_PIN_MAX       64u
#define KFP_PIN_RETRIES   8u

#ifdef __cplusplus
}
#endif
#endif /* KEYFOB_PROTOCOL_H */
