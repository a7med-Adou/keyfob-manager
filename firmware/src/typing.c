/*
 * typing.c - ASCII -> HID boot keyboard reports.
 *
 * Supports printable ASCII (0x20..0x7E) with the standard US layout mapping.
 * Output is typed through the keyboard HID interface; the host sees it as a
 * normal keyboard, which is exactly how the original device's slots behave.
 */
#include "typing.h"
#include "tusb.h"
#include "pico/stdlib.h"
#include <string.h>

#define KEY_INTF 1

typedef struct {
    char     text[128];
    size_t   pos;
    bool     active;
    bool     pressing;      /* true = key down phase, false = release phase */
    uint8_t  keycode;
    uint8_t  modifier;
    uint32_t last_switch_ms;
} typing_state_t;

static typing_state_t s_typing;

void typing_init(void) {
    memset(&s_typing, 0, sizeof(s_typing));
}

/* --- ASCII to HID keycode (US layout) ------------------------------------- */
static bool ascii_to_hid(char c, uint8_t *keycode, uint8_t *modifier) {
    *modifier = 0;
    if (c >= 'a' && c <= 'z') { *keycode = (uint8_t)(0x04 + (c - 'a')); return true; }
    if (c >= 'A' && c <= 'Z') { *keycode = (uint8_t)(0x04 + (c - 'A')); *modifier = 0x02; return true; }
    if (c >= '1' && c <= '9') { *keycode = (uint8_t)(0x1E + (c - '1')); return true; }
    if (c == '0') { *keycode = 0x27; return true; }
    switch (c) {
    case ' ':  *keycode = 0x2C; return true;
    case '\n': /* fall through: Enter */
    case '\r': *keycode = 0x28; return true;
    case '!': *keycode = 0x1E; *modifier = 0x02; return true;
    case '@': *keycode = 0x1F; *modifier = 0x02; return true;
    case '#': *keycode = 0x20; *modifier = 0x02; return true;
    case '$': *keycode = 0x21; *modifier = 0x02; return true;
    case '%': *keycode = 0x22; *modifier = 0x02; return true;
    case '^': *keycode = 0x23; *modifier = 0x02; return true;
    case '&': *keycode = 0x24; *modifier = 0x02; return true;
    case '*': *keycode = 0x25; *modifier = 0x02; return true;
    case '(': *keycode = 0x26; *modifier = 0x02; return true;
    case ')': *keycode = 0x27; *modifier = 0x02; return true;
    case '-': *keycode = 0x2D; return true;
    case '_': *keycode = 0x2D; *modifier = 0x02; return true;
    case '=': *keycode = 0x2E; return true;
    case '+': *keycode = 0x2E; *modifier = 0x02; return true;
    case '[': *keycode = 0x2F; return true;
    case '{': *keycode = 0x2F; *modifier = 0x02; return true;
    case ']': *keycode = 0x30; return true;
    case '}': *keycode = 0x30; *modifier = 0x02; return true;
    case '\\': *keycode = 0x31; return true;
    case '|': *keycode = 0x31; *modifier = 0x02; return true;
    case ';': *keycode = 0x33; return true;
    case ':': *keycode = 0x33; *modifier = 0x02; return true;
    case '\'': *keycode = 0x34; return true;
    case '"': *keycode = 0x34; *modifier = 0x02; return true;
    case '`': *keycode = 0x35; return true;
    case '~': *keycode = 0x35; *modifier = 0x02; return true;
    case ',': *keycode = 0x36; return true;
    case '<': *keycode = 0x36; *modifier = 0x02; return true;
    case '.': *keycode = 0x37; return true;
    case '>': *keycode = 0x37; *modifier = 0x02; return true;
    case '/': *keycode = 0x38; return true;
    case '?': *keycode = 0x38; *modifier = 0x02; return true;
    case '\t': *keycode = 0x2B; return true;
    default: return false; /* unsupported character -> skipped */
    }
}

bool typing_queue_text(const char *text) {
    if (s_typing.active) return false;
    if (!text) return false;
    size_t n = strlen(text);
    if (n >= sizeof(s_typing.text)) n = sizeof(s_typing.text) - 1;
    if (n == 0) return false;
    memcpy(s_typing.text, text, n);
    s_typing.text[n] = '\0';
    s_typing.pos = 0;
    s_typing.active = true;
    s_typing.pressing = false;
    s_typing.last_switch_ms = 0;
    return true;
}

bool typing_task(void) {
    if (!s_typing.active) return false;
    if (!tud_hid_n_ready(KEY_INTF)) return true;

    uint32_t now = to_ms_since_boot(get_absolute_time());
    if (now - s_typing.last_switch_ms < 8) return true;  /* keystroke pacing */
    s_typing.last_switch_ms = now;

    uint8_t keys[6] = {0};
    if (s_typing.pressing) {
        /* release phase */
        s_typing.pressing = false;
        tud_hid_n_keyboard_report(KEY_INTF, 1, 0, keys); /* all zeros = release */
        return true;
    }

    /* advance to next typable character */
    uint8_t kc = 0, mod = 0;
    bool found = false;
    while (s_typing.text[s_typing.pos] != '\0') {
        char c = s_typing.text[s_typing.pos++];
        if (ascii_to_hid(c, &kc, &mod)) { found = true; break; }
    }
    if (!found) {
        s_typing.active = false;
        tud_hid_n_keyboard_report(KEY_INTF, 1, 0, keys);
        return false;
    }
    s_typing.pressing = true;
    keys[0] = kc;
    tud_hid_n_keyboard_report(KEY_INTF, 1, mod, keys);
    return true;
}
