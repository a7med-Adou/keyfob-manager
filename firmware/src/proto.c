/*
 * proto.c - KeyFob vendor protocol implementation (see docs/protocol.md).
 *
 * Structure:
 *   - OUT reports are assembled into messages (init/continuation framing).
 *   - A complete message is dispatched in the main loop (never in the USB
 *     callback), so handlers may block (touch wait) while a tick callback
 *     keeps tud_task() and the LED running.
 *   - Responses are streamed back as 64-byte reports.
 */
#include "proto.h"
#include "keyfob_protocol.h"
#include "store.h"
#include "crypto/hmac.h"
#include "crypto/sha256.h"
#include "otp.h"
#include "typing.h"
#include "presence.h"
#include "led.h"

#include "tusb.h"
#include "pico/stdlib.h"
#include "pico/rand.h"
#include "pico/unique_id.h"
#include "pico/bootrom.h"
#include "boot/picoboot_constants.h"
#include "hardware/watchdog.h"
#include <string.h>

#define VENDOR_INTF 0

#define FW_VERSION    0x0100u   /* 1.0 */
#define PROTO_VERSION 0x0001u
#define PRODUCT_NAME  "KeyFob"
#define PLATFORM_NAME "RP2350"

/* --- small helpers ---------------------------------------------------------- */
static size_t kstrnlen(const char *s, size_t max) {
    size_t n = 0;
    while (n < max && s[n] != '\0') n++;
    return n;
}

/* --- receive assembly ------------------------------------------------------- */
static struct {
    uint32_t cid;
    uint8_t  seq;
    uint16_t cmd;
    uint16_t len;      /* total payload length */
    uint16_t got;      /* payload bytes received so far */
    bool     active;
    uint8_t  buf[KFP_MAX_MESSAGE];
} s_msg;

/* --- response streaming ------------------------------------------------------ */
static struct {
    uint32_t cid;
    uint8_t  seq;
    uint8_t  buf[KFP_MAX_MESSAGE];
    uint16_t len;
    uint16_t sent;
    bool     active;
} s_resp;

/* --- device state ------------------------------------------------------------ */
static uint64_t s_unix_time;
static bool     s_unlocked;
static uint8_t  s_retries_left = KFP_PIN_RETRIES;

/* Complete command payload, copied out of the reassembly buffer before
 * dispatch (a new OUT report can arrive while a handler runs, e.g. during a
 * touch wait). Static: 2 KiB must not live on the stack. */
static uint8_t s_dispatch_buf[KFP_MAX_MESSAGE];

/* Reboots are deferred until the OK response has been streamed out (and a
 * short grace period has passed), otherwise the host never receives it. */
typedef enum { REBOOT_NONE = 0, REBOOT_NORMAL, REBOOT_BOOTSEL } reboot_request_t;
static reboot_request_t s_reboot_pending = REBOOT_NONE;
static uint32_t         s_reboot_at_ms;
#define REBOOT_GRACE_MS 100u

/* forward decls */
static void dispatch_command(uint16_t cmd, const uint8_t *payload, uint16_t len);
static void respond(uint8_t status, const uint8_t *data, uint16_t len);
static uint16_t build_info(uint8_t *out);
static uint16_t build_state(uint8_t *out);
static uint16_t build_memory(uint8_t *out);
static uint16_t build_config(uint8_t *out);
static bool pin_matches(const char *pin);
static bool pin_is_set(void);
static void hash_pin(const char *pin, const uint8_t salt[16], uint8_t out[32]);
static void apply_idle_led(void);

/* ======================================================================== */
void proto_init(void) {
    memset(&s_msg, 0, sizeof(s_msg));
    memset(&s_resp, 0, sizeof(s_resp));
    s_retries_left = store_get()->pin.retries_left;
    apply_idle_led();
}

void proto_apply_idle_led(void) {
    apply_idle_led();
}

static void apply_idle_led(void) {
    const kf_state_t *st = store_get();
    led_set_brightness(st->config.led_brightness);
    if (st->pin.locked) {
        led_set_status(LED_LOCKED);
    } else if (st->config.flags & KFP_FLAG_LED_STEADY) {
        led_set_status(LED_IDLE_STEADY);
    } else {
        led_set_status(LED_IDLE);
    }
}

/* --- framing ----------------------------------------------------------------- */
void proto_on_out_report(const uint8_t report[KFP_REPORT_SIZE]) {
    uint32_t cid;
    memcpy(&cid, report, 4);
    uint8_t seq = report[4];
    const uint8_t *data = report + 5;

    if (seq & KFP_SEQ_INIT) {
        if (s_msg.active) return;   /* previous message unfinished: drop */
        uint16_t cmd = data[0];
        uint16_t len = (uint16_t)(data[1] | (data[2] << 8));
        if (len > KFP_MAX_MESSAGE - 3) return;
        s_msg.cid = cid;
        s_msg.seq = (uint8_t)(seq & 0x7Fu);
        s_msg.cmd = cmd;
        s_msg.len = len;
        size_t avail = (size_t)(3 + len);
        size_t take = KFP_PAYLOAD_PER_REPORT < avail ? KFP_PAYLOAD_PER_REPORT : avail;
        memcpy(s_msg.buf, data + 3, take - 3);
        s_msg.got = (uint16_t)(take - 3);
        s_msg.active = true;
    } else {
        if (!s_msg.active) return;
        size_t remaining = (size_t)s_msg.len - s_msg.got;
        size_t take = KFP_PAYLOAD_PER_REPORT < remaining ? KFP_PAYLOAD_PER_REPORT : remaining;
        memcpy(s_msg.buf + s_msg.got, data, take);
        s_msg.got = (uint16_t)(s_msg.got + take);
    }
}

bool proto_task(void) {
    /* stream pending response */
    if (s_resp.active) {
        if (s_resp.sent >= s_resp.len) {
            s_resp.active = false;
        } else if (tud_hid_n_ready(VENDOR_INTF)) {
            uint8_t report[KFP_REPORT_SIZE];
            memset(report, 0, sizeof(report));
            memcpy(&report[0], &s_resp.cid, 4);
            report[4] = (s_resp.sent == 0) ? (uint8_t)(KFP_SEQ_INIT | s_resp.seq)
                                           : s_resp.seq;
            uint16_t take = (uint16_t)(s_resp.len - s_resp.sent);
            if (take > KFP_PAYLOAD_PER_REPORT) take = KFP_PAYLOAD_PER_REPORT;
            memcpy(report + 5, s_resp.buf + s_resp.sent, take);
            if (tud_hid_n_report(VENDOR_INTF, 0, report, KFP_REPORT_SIZE)) {
                s_resp.sent = (uint16_t)(s_resp.sent + take);
            }
        }
        return true;
    }

    /* dispatch a complete command */
    if (s_msg.active && s_msg.got >= s_msg.len) {
        uint16_t plen = s_msg.len;
        uint8_t cmd = (uint8_t)s_msg.cmd;
        uint8_t seq = s_msg.seq;
        uint32_t cid = s_msg.cid;
        memcpy(s_dispatch_buf, s_msg.buf, plen);
        s_msg.active = false;

        s_resp.cid = cid;
        s_resp.seq = seq;
        s_resp.sent = 0;
        s_resp.len = 0;
        dispatch_command(cmd, s_dispatch_buf, plen);
        if (s_resp.len > 0) s_resp.active = true;
        return true;
    }

    /* perform a deferred reboot once the response is on the wire */
    if (s_reboot_pending != REBOOT_NONE &&
        to_ms_since_boot(get_absolute_time()) >= s_reboot_at_ms) {
        reboot_request_t req = s_reboot_pending;
        s_reboot_pending = REBOOT_NONE;   /* don't re-trigger while the reset lands */
        if (req == REBOOT_BOOTSEL) {
            rom_reboot(REBOOT2_FLAG_REBOOT_TYPE_BOOTSEL, 0, 0, 0);
        } else {
            watchdog_reboot(0, 0, 10);
        }
    }
    return false;
}

static void respond(uint8_t status, const uint8_t *data, uint16_t len) {
    /* message shape: STATUS(1) | LEN(2, LE) | DATA */
    if ((uint32_t)3 + len > sizeof(s_resp.buf)) len = (uint16_t)(sizeof(s_resp.buf) - 3);
    s_resp.buf[0] = status;
    s_resp.buf[1] = (uint8_t)(len & 0xFF);
    s_resp.buf[2] = (uint8_t)(len >> 8);
    if (len && data) memcpy(s_resp.buf + 3, data, len);
    s_resp.len = (uint16_t)(3 + len);
    s_resp.sent = 0;
}

/* --- PIN helpers ---------------------------------------------------------------- */
static void hash_pin(const char *pin, const uint8_t salt[16], uint8_t out[32]) {
    sha256_ctx ctx;
    uint8_t tmp[32];
    sha256_init(&ctx);
    sha256_update(&ctx, salt, 16);
    sha256_update(&ctx, pin, strlen(pin));
    sha256_final(&ctx, tmp);
    for (uint32_t i = 0; i < KFP_PIN_ITERS; i++) {
        sha256_once(tmp, 32, tmp);
    }
    memcpy(out, tmp, 32);
}

static bool pin_is_set(void) {
    /* A set PIN is stored as a non-zero hash; "no PIN" is an all-zero hash
     * (factory defaults/reset). Check all 32 bytes, not just the first 8. */
    const uint8_t *h = store_get()->pin.hash;
    uint8_t acc = 0;
    for (int i = 0; i < 32; i++) acc |= h[i];
    return acc != 0;
}

/* Constant-time comparison, so PIN hash checks do not leak a matching
 * prefix through response timing. */
static bool ct_equal(const uint8_t *a, const uint8_t *b, size_t n) {
    uint8_t diff = 0;
    for (size_t i = 0; i < n; i++) diff |= (uint8_t)(a[i] ^ b[i]);
    return diff == 0;
}

static bool pin_matches(const char *pin) {
    uint8_t h[32];
    hash_pin(pin, store_get()->pin.salt, h);
    return ct_equal(h, store_get()->pin.hash, 32);
}

/* require unlocked (PIN verified) for management actions */
static bool require_unlocked(void) {
    if (!pin_is_set()) return true;   /* no PIN configured: management open */
    if (s_unlocked) return true;
    respond(KFP_ERR_PIN_REQUIRED, NULL, 0);
    return false;
}

/* record a failed PIN attempt; responds appropriately */
static void pin_fail(void) {
    kf_state_t *st = store_edit();
    if (s_retries_left > 0) s_retries_left--;
    st->pin.retries_left = s_retries_left;
    if (s_retries_left == 0) {
        st->pin.locked = 1;
        store_commit();
        apply_idle_led();
    } else {
        store_commit();
    }
    respond(KFP_ERR_PIN_INVALID, &s_retries_left, 1);
}

/* ======================================================================== */
static uint16_t build_info(uint8_t *out) {
    char serial[2 * PICO_UNIQUE_BOARD_ID_SIZE_BYTES + 1];
    pico_get_unique_board_id_string(serial, sizeof(serial));
    uint16_t p = 0;
    out[p++] = (uint8_t)(PROTO_VERSION & 0xFF);
    out[p++] = (uint8_t)(PROTO_VERSION >> 8);
    out[p++] = (uint8_t)(FW_VERSION & 0xFF);
    out[p++] = (uint8_t)(FW_VERSION >> 8);
    memset(out + p, 0, 16);
    memcpy(out + p, PRODUCT_NAME, kstrnlen(PRODUCT_NAME, 16));
    p += 16;
    memset(out + p, 0, 8);
    memcpy(out + p, PLATFORM_NAME, kstrnlen(PLATFORM_NAME, 8));
    p += 8;
    memcpy(out + p, serial, 16);
    p += 16;
    uint32_t flags = pin_is_set() ? KFP_INFO_FLAG_PIN_SET : 0;
    memcpy(out + p, &flags, 4);
    p += 4;
    return p;
}

static uint16_t build_state(uint8_t *out) {
    const kf_state_t *st = store_get();
    uint16_t p = 0;
    /* "locked" = a PIN is set AND this session is not unlocked yet.
     * A device with no PIN configured is open for management. */
    out[p++] = (uint8_t)((pin_is_set() && !s_unlocked) ? 1 : 0);
    out[p++] = (uint8_t)(pin_is_set() ? 1 : 0);
    out[p++] = s_retries_left;
    for (unsigned i = 0; i < KFP_SLOT_COUNT; i++) out[p++] = st->slots[i].type;
    out[p++] = st->oath_count;
    out[p++] = (uint8_t)(presence_raw() ? 1 : 0);
    return p;
}

static uint16_t build_memory(uint8_t *out) {
    /* "files" = stored records, matching the app's Memory Info semantics */
    uint32_t total = 2 * 4096u;                     /* two storage sectors */
    uint32_t used = store_used_bytes();
    uint32_t free = total - used;
    uint32_t files = store_records();
    uint16_t p = 0;
    memcpy(out + p, &total, 4); p += 4;
    memcpy(out + p, &used, 4); p += 4;
    memcpy(out + p, &free, 4); p += 4;
    memcpy(out + p, &files, 4); p += 4;
    return p;
}

static uint16_t build_config(uint8_t *out) {
    memcpy(out, &store_get()->config, KFP_CONFIG_SIZE);
    return (uint16_t)KFP_CONFIG_SIZE;
}

/* ======================================================================== */
static void dispatch_command(uint16_t cmd, const uint8_t *payload, uint16_t len) {
    kf_state_t *st = store_edit();

    switch (cmd) {
    case KFP_CMD_PING: {
        if (len > 512) { respond(KFP_ERR_LENGTH, NULL, 0); break; }
        respond(KFP_OK, payload, len);
        break;
    }

    case KFP_CMD_INFO: {
        uint8_t out[64];
        respond(KFP_OK, out, build_info(out));
        break;
    }

    case KFP_CMD_MEMORY: {
        uint8_t out[16];
        respond(KFP_OK, out, build_memory(out));
        break;
    }

    case KFP_CMD_REBOOT:
        respond(KFP_OK, NULL, 0);
        s_reboot_pending = REBOOT_NORMAL;
        s_reboot_at_ms = to_ms_since_boot(get_absolute_time()) + REBOOT_GRACE_MS;
        break;

    case KFP_CMD_REBOOT_BOOTSEL:
        respond(KFP_OK, NULL, 0);
        s_reboot_pending = REBOOT_BOOTSEL;
        s_reboot_at_ms = to_ms_since_boot(get_absolute_time()) + REBOOT_GRACE_MS;
        break;

    case KFP_CMD_SET_TIME:
        if (len < 8) { respond(KFP_ERR_LENGTH, NULL, 0); break; }
        memcpy(&s_unix_time, payload, 8);
        respond(KFP_OK, NULL, 0);
        break;

    case KFP_CMD_GET_TIME:
        respond(KFP_OK, (const uint8_t *)&s_unix_time, 8);
        break;

    case KFP_CMD_GET_CONFIG: {
        uint8_t out[KFP_CONFIG_SIZE];
        respond(KFP_OK, out, build_config(out));
        break;
    }

    case KFP_CMD_SET_CONFIG: {
        if (!require_unlocked()) break;
        if (len < KFP_CONFIG_SIZE) { respond(KFP_ERR_LENGTH, NULL, 0); break; }
        const kfp_config_t *in = (const kfp_config_t *)payload;
        kfp_config_t *cfg = &st->config;
        if (in->present_mask & KFP_CONFIG_PRESENT_BRIGHTNESS) {
            uint8_t b = in->led_brightness > 15 ? 15 : in->led_brightness;
            cfg->led_brightness = b;
            led_set_brightness(b);
        }
        if (in->present_mask & KFP_CONFIG_PRESENT_FLAGS) cfg->flags = in->flags;
        if (in->present_mask & KFP_CONFIG_PRESENT_TIMEOUT) {
            uint8_t t = in->presence_timeout;
            cfg->presence_timeout = t < 1 ? 1 : (t > 60 ? 60 : t);
        }
        if (in->present_mask & KFP_CONFIG_PRESENT_NAME) {
            memcpy(cfg->name, in->name, KFP_NAME_MAX);
            cfg->name[KFP_NAME_MAX - 1] = '\0';
        }
        if (!store_commit()) { respond(KFP_ERR_STORAGE, NULL, 0); break; }
        apply_idle_led();
        respond(KFP_OK, NULL, 0);
        break;
    }

    case KFP_CMD_GET_STATE: {
        uint8_t out[16];
        respond(KFP_OK, out, build_state(out));
        break;
    }

    case KFP_CMD_PIN_SET: {
        if (pin_is_set()) { respond(KFP_ERR_PIN_EXISTS, NULL, 0); break; }
        size_t pl = kstrnlen((const char *)payload, len);
        if (pl < KFP_PIN_MIN || pl > KFP_PIN_MAX || (pl < len && payload[pl] != 0)) {
            respond(KFP_ERR_INVALID, NULL, 0);
            break;
        }
        char pin[KFP_PIN_MAX + 1];
        memcpy(pin, payload, pl);
        pin[pl] = '\0';
        for (uint32_t i = 0; i < 16; i += 4) {
            uint32_t r = get_rand_32();
            memcpy(&st->pin.salt[i], &r, 4);
        }
        hash_pin(pin, st->pin.salt, st->pin.hash);
        s_retries_left = KFP_PIN_RETRIES;
        st->pin.retries_left = KFP_PIN_RETRIES;
        st->pin.locked = 0;
        if (!store_commit()) { respond(KFP_ERR_STORAGE, NULL, 0); break; }
        s_unlocked = true;
        apply_idle_led();
        respond(KFP_OK, NULL, 0);
        break;
    }

    case KFP_CMD_PIN_CHANGE: {
        if (!require_unlocked()) break;
        if (!pin_is_set()) { respond(KFP_ERR_NO_PIN, NULL, 0); break; }
        if (st->pin.locked) { respond(KFP_ERR_PIN_REQUIRED, NULL, 0); break; }
        const char *old_pin = (const char *)payload;
        size_t ol = kstrnlen(old_pin, len);
        if (ol == 0 || ol >= len) { respond(KFP_ERR_LENGTH, NULL, 0); break; }
        const char *new_pin = (const char *)payload + ol + 1;
        size_t nl = kstrnlen(new_pin, (size_t)(len - ol - 1));
        if (nl < KFP_PIN_MIN || nl > KFP_PIN_MAX) { respond(KFP_ERR_INVALID, NULL, 0); break; }
        char oldbuf[KFP_PIN_MAX + 1];
        memcpy(oldbuf, old_pin, ol);
        oldbuf[ol] = '\0';
        if (!pin_matches(oldbuf)) { pin_fail(); break; }
        s_retries_left = KFP_PIN_RETRIES;
        st->pin.retries_left = KFP_PIN_RETRIES;
        hash_pin(new_pin, st->pin.salt, st->pin.hash);
        if (!store_commit()) { respond(KFP_ERR_STORAGE, NULL, 0); break; }
        respond(KFP_OK, NULL, 0);
        break;
    }

    case KFP_CMD_PIN_VERIFY: {
        if (!pin_is_set()) { respond(KFP_ERR_NO_PIN, NULL, 0); break; }
        size_t pl = kstrnlen((const char *)payload, len);
        if (pl < KFP_PIN_MIN || pl > KFP_PIN_MAX) { respond(KFP_ERR_INVALID, NULL, 0); break; }
        if (st->pin.locked) { respond(KFP_ERR_PIN_REQUIRED, NULL, 0); break; }
        char pin[KFP_PIN_MAX + 1];
        memcpy(pin, payload, pl);
        pin[pl] = '\0';
        if (!pin_matches(pin)) { pin_fail(); break; }
        s_retries_left = KFP_PIN_RETRIES;
        st->pin.retries_left = KFP_PIN_RETRIES;
        store_commit();
        s_unlocked = true;
        apply_idle_led();
        respond(KFP_OK, NULL, 0);
        break;
    }

    case KFP_CMD_LOCK:
        s_unlocked = false;
        respond(KFP_OK, NULL, 0);
        break;

    case KFP_CMD_SLOT_GET: {
        if (len < 1 || payload[0] >= KFP_SLOT_COUNT) { respond(KFP_ERR_INVALID, NULL, 0); break; }
        uint8_t out[KFP_SLOT_SIZE];
        kfp_slot_t s = st->slots[payload[0]];
        s.index = payload[0];
        s.secret_len = 0;                 /* secrets never leave the device */
        memset(s.secret, 0, sizeof(s.secret));
        memcpy(out, &s, sizeof(s));
        respond(KFP_OK, out, (uint16_t)sizeof(out));
        break;
    }

    case KFP_CMD_SLOT_SET: {
        if (!require_unlocked()) break;
        if (len < KFP_SLOT_SIZE) { respond(KFP_ERR_LENGTH, NULL, 0); break; }
        const kfp_slot_t *in = (const kfp_slot_t *)payload;
        if (in->index >= KFP_SLOT_COUNT || in->type > KFP_SLOT_CHALRESP) {
            respond(KFP_ERR_INVALID, NULL, 0);
            break;
        }
        if (in->type != KFP_SLOT_EMPTY) {
            if (in->secret_len == 0 || in->secret_len > KFP_SECRET_MAX) {
                respond(KFP_ERR_INVALID, NULL, 0);
                break;
            }
            if (in->type == KFP_SLOT_CHALRESP && in->secret_len < 16) {
                respond(KFP_ERR_INVALID, NULL, 0);
                break;
            }
            if (in->type == KFP_SLOT_HOTP && in->secret_len < 16) {
                respond(KFP_ERR_INVALID, NULL, 0);
                break;
            }
        }
        kfp_slot_t *s = &st->slots[in->index];
        uint8_t idx = in->index;
        memset(s, 0, sizeof(*s));
        s->index = idx;
        s->type = in->type;
        s->require_touch = in->require_touch ? 1 : 0;
        s->counter = in->counter;
        s->secret_len = in->secret_len;
        memcpy(s->secret, in->secret, in->secret_len);
        if (!store_commit()) { respond(KFP_ERR_STORAGE, NULL, 0); break; }
        respond(KFP_OK, NULL, 0);
        break;
    }

    case KFP_CMD_SLOT_CLEAR: {
        if (!require_unlocked()) break;
        if (len < 1 || payload[0] >= KFP_SLOT_COUNT) { respond(KFP_ERR_INVALID, NULL, 0); break; }
        uint8_t idx = payload[0];
        memset(&st->slots[idx], 0, sizeof(kfp_slot_t));
        st->slots[idx].index = idx;
        st->slots[idx].type = KFP_SLOT_EMPTY;
        if (!store_commit()) { respond(KFP_ERR_STORAGE, NULL, 0); break; }
        respond(KFP_OK, NULL, 0);
        break;
    }

    case KFP_CMD_SLOT_TYPE: {
        if (len < 1 || payload[0] >= KFP_SLOT_COUNT) { respond(KFP_ERR_INVALID, NULL, 0); break; }
        uint8_t idx = payload[0];
        const kfp_slot_t *s = &st->slots[idx];
        if (s->type != KFP_SLOT_PASSWORD && s->type != KFP_SLOT_HOTP) {
            respond(KFP_ERR_NO_SLOT, NULL, 0);
            break;
        }
        if (!(st->config.flags & KFP_FLAG_KEYBOARD_ENABLED)) {
            respond(KFP_ERR_KEYBOARD, NULL, 0);
            break;
        }
        if (s->require_touch || (st->config.flags & KFP_FLAG_TYPING_NEEDS_TOUCH)) {
            led_set_status(LED_PRESENCE);
            if (!presence_wait((uint32_t)st->config.presence_timeout * 1000u)) {
                led_error_flash();
                apply_idle_led();
                respond(KFP_ERR_TOUCH_TIMEOUT, NULL, 0);
                break;
            }
        }
        char text[80];
        if (s->type == KFP_SLOT_PASSWORD) {
            size_t n = s->secret_len < sizeof(text) - 1 ? s->secret_len : sizeof(text) - 1;
            memcpy(text, s->secret, n);
            text[n] = '\0';
        } else {
            if (hotp(s->secret, s->secret_len, KFP_ALGO_SHA1, s->counter, 6,
                     text, sizeof(text)) < 0) {
                respond(KFP_ERR_INTERNAL, NULL, 0);
                break;
            }
            st->slots[idx].counter = s->counter + 1;
            store_commit();
        }
        if (!typing_queue_text(text)) {
            apply_idle_led();
            respond(KFP_ERR_BUSY, NULL, 0);
            break;
        }
        led_set_status(LED_PROCESSING);
        respond(KFP_OK, NULL, 0);
        break;
    }

    case KFP_CMD_CHALRESP: {
        if (len < 5 || payload[0] >= KFP_SLOT_COUNT) { respond(KFP_ERR_INVALID, NULL, 0); break; }
        const kfp_slot_t *s = &st->slots[payload[0]];
        if (s->type != KFP_SLOT_CHALRESP || s->secret_len == 0) {
            respond(KFP_ERR_NO_SLOT, NULL, 0);
            break;
        }
        uint16_t clen = (uint16_t)(len - 4);
        if (clen == 0 || clen > 128) { respond(KFP_ERR_LENGTH, NULL, 0); break; }
        if (payload[1] || s->require_touch) {
            led_set_status(LED_PRESENCE);
            bool ok = presence_wait((uint32_t)st->config.presence_timeout * 1000u);
            if (!ok) {
                led_error_flash();
                apply_idle_led();
                respond(KFP_ERR_TOUCH_TIMEOUT, NULL, 0);
                break;
            }
        }
        uint8_t mac[32];
        hmac_sha256(s->secret, s->secret_len, payload + 4, clen, mac);
        apply_idle_led();
        respond(KFP_OK, mac, 32);
        break;
    }

    case KFP_CMD_OATH_LIST: {
        uint8_t out[1 + KFP_OATH_MAX * (KFP_OATH_LABEL_MAX + 3)];
        uint16_t p = 0;
        out[p++] = st->oath_count;
        for (unsigned i = 0; i < st->oath_count && i < KFP_OATH_MAX; i++) {
            memcpy(out + p, st->oath[i].label, KFP_OATH_LABEL_MAX);
            p += KFP_OATH_LABEL_MAX;
            out[p++] = st->oath[i].kind;
            out[p++] = st->oath[i].digits;
            out[p++] = st->oath[i].period;
        }
        respond(KFP_OK, out, p);
        break;
    }

    case KFP_CMD_OATH_ADD: {
        if (!require_unlocked()) break;
        if (len < KFP_OATH_SIZE) { respond(KFP_ERR_LENGTH, NULL, 0); break; }
        kfp_oath_t in;
        memcpy(&in, payload, sizeof(in));
        in.label[KFP_OATH_LABEL_MAX - 1] = '\0';
        if (in.label[0] == '\0' || in.kind > KFP_OATH_HOTP ||
            in.algo > KFP_ALGO_SHA256 || in.digits < 6 || in.digits > 8 ||
            in.secret_len == 0 || in.secret_len > KFP_SECRET_MAX) {
            respond(KFP_ERR_INVALID, NULL, 0);
            break;
        }
        bool dup = false;
        for (int i = 0; i < st->oath_count; i++) {
            if (strncmp(st->oath[i].label, in.label, KFP_OATH_LABEL_MAX) == 0) { dup = true; break; }
        }
        if (dup) { respond(KFP_ERR_INVALID, NULL, 0); break; }
        if (st->oath_count >= KFP_OATH_MAX) { respond(KFP_ERR_FULL, NULL, 0); break; }
        kfp_oath_t *o = &st->oath[st->oath_count];
        memset(o, 0, sizeof(*o));
        memcpy(o->label, in.label, KFP_OATH_LABEL_MAX);
        o->kind = in.kind;
        o->algo = in.algo;
        o->digits = in.digits;
        o->period = in.period ? in.period : 30;
        o->counter = in.counter;
        o->secret_len = in.secret_len;
        memcpy(o->secret, in.secret, in.secret_len);
        st->oath_count++;
        if (!store_commit()) { st->oath_count--; respond(KFP_ERR_STORAGE, NULL, 0); break; }
        respond(KFP_OK, NULL, 0);
        break;
    }

    case KFP_CMD_OATH_DEL: {
        if (!require_unlocked()) break;
        size_t ll = kstrnlen((const char *)payload, len);
        if (ll == 0 || ll >= KFP_OATH_LABEL_MAX) { respond(KFP_ERR_INVALID, NULL, 0); break; }
        char label[KFP_OATH_LABEL_MAX];
        memcpy(label, payload, ll);
        label[ll] = '\0';
        int found = -1;
        for (int i = 0; i < st->oath_count; i++) {
            if (strncmp(st->oath[i].label, label, KFP_OATH_LABEL_MAX) == 0) { found = i; break; }
        }
        if (found < 0) { respond(KFP_ERR_NO_SLOT, NULL, 0); break; }
        for (int i = found; i < st->oath_count - 1; i++) st->oath[i] = st->oath[i + 1];
        st->oath_count--;
        memset(&st->oath[st->oath_count], 0, sizeof(kfp_oath_t));
        if (!store_commit()) { respond(KFP_ERR_STORAGE, NULL, 0); break; }
        respond(KFP_OK, NULL, 0);
        break;
    }

    case KFP_CMD_OATH_CODE: {
        size_t ll = kstrnlen((const char *)payload, len);
        if (ll == 0 || ll >= KFP_OATH_LABEL_MAX) { respond(KFP_ERR_INVALID, NULL, 0); break; }
        char label[KFP_OATH_LABEL_MAX];
        memcpy(label, payload, ll);
        label[ll] = '\0';
        kfp_oath_t *o = NULL;
        for (int i = 0; i < st->oath_count; i++) {
            if (strncmp(st->oath[i].label, label, KFP_OATH_LABEL_MAX) == 0) { o = &st->oath[i]; break; }
        }
        if (!o) { respond(KFP_ERR_NO_SLOT, NULL, 0); break; }
        char code[10];
        uint8_t kind;
        if (o->kind == KFP_OATH_TOTP) {
            if (s_unix_time == 0) { respond(KFP_ERR_INVALID, NULL, 0); break; }
            if (totp(o->secret, o->secret_len, o->algo, s_unix_time, o->period,
                     o->digits, code, sizeof(code)) < 0) {
                respond(KFP_ERR_INTERNAL, NULL, 0);
                break;
            }
            kind = 0;
        } else {
            if (hotp(o->secret, o->secret_len, o->algo, o->counter, o->digits,
                     code, sizeof(code)) < 0) {
                respond(KFP_ERR_INTERNAL, NULL, 0);
                break;
            }
            kind = 1;
            o->counter = o->counter + 1;
            store_commit();
        }
        uint8_t out[12];
        size_t cl = strlen(code);
        out[0] = kind;
        memcpy(out + 1, code, cl);
        respond(KFP_OK, out, (uint16_t)(1 + cl));
        break;
    }

    case KFP_CMD_FACTORY_RESET: {
        if (len < 1 || payload[0] != 0x5A) { respond(KFP_ERR_INVALID, NULL, 0); break; }
        led_set_status(LED_PRESENCE);
        if (!presence_wait(30000)) {
            led_error_flash();
            apply_idle_led();
            respond(KFP_ERR_TOUCH_TIMEOUT, NULL, 0);
            break;
        }
        memset(st->pin.salt, 0, sizeof(st->pin.salt));
        memset(st->pin.hash, 0, sizeof(st->pin.hash));
        st->pin.retries_left = KFP_PIN_RETRIES;
        st->pin.locked = 0;
        for (unsigned i = 0; i < KFP_SLOT_COUNT; i++) {
            memset(&st->slots[i], 0, sizeof(kfp_slot_t));
            st->slots[i].index = (uint8_t)i;
            st->slots[i].type = KFP_SLOT_EMPTY;
        }
        memset(st->oath, 0, sizeof(st->oath));
        st->oath_count = 0;
        s_unlocked = false;
        s_retries_left = KFP_PIN_RETRIES;
        if (!store_commit()) { respond(KFP_ERR_STORAGE, NULL, 0); break; }
        apply_idle_led();
        respond(KFP_OK, NULL, 0);
        break;
    }

    default:
        respond(KFP_ERR_INVALID, NULL, 0);
        break;
    }
}
