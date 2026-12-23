#include "presence.h"
#include "pico/stdlib.h"
#include "hardware/gpio.h"

#define PRESENCE_GPIO 8

void presence_init(void) {
    gpio_init(PRESENCE_GPIO);
    gpio_set_dir(PRESENCE_GPIO, GPIO_IN);
    gpio_pull_up(PRESENCE_GPIO);
}

bool presence_raw(void) {
    return gpio_get(PRESENCE_GPIO) == 0;
}

static void (*s_tick)(void);

void presence_set_tick(void (*fn)(void)) {
    s_tick = fn;
}

bool presence_wait(uint32_t timeout_ms) {
    /* simple debounce: contact must read pressed for ~20 ms */
    uint32_t start = to_ms_since_boot(get_absolute_time());
    uint32_t pressed_since = 0;
    bool pressed = false;
    for (;;) {
        if (s_tick) s_tick();
        bool now_pressed = presence_raw();
        if (now_pressed && !pressed) {
            pressed = true;
            pressed_since = to_ms_since_boot(get_absolute_time());
        } else if (!now_pressed) {
            pressed = false;
        } else if (pressed &&
                   to_ms_since_boot(get_absolute_time()) - pressed_since >= 20) {
            /* small extra hold so the release is deliberate too; bounded by
             * the same timeout so a stuck-held pad cannot hang the command */
            uint32_t hold_start = to_ms_since_boot(get_absolute_time());
            while (presence_raw()) {
                if (s_tick) s_tick();
                tight_loop_contents();
                if (to_ms_since_boot(get_absolute_time()) - hold_start > timeout_ms) {
                    return false;
                }
            }
            return true;
        }
        if (to_ms_since_boot(get_absolute_time()) - start > timeout_ms) {
            return false;
        }
        sleep_ms(5);
    }
}
