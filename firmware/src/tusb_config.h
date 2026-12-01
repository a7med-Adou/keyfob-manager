/*
 * tusb_config.h - TinyUSB configuration for the KeyFob composite device.
 * Interfaces: 0 = vendor HID (management protocol), 1 = HID keyboard (typing).
 */
#ifndef _TUSB_CONFIG_H_
#define _TUSB_CONFIG_H_

#ifdef __cplusplus
extern "C" {
#endif

#define CFG_TUSB_MCU OPT_MCU_RP2040
#define CFG_TUSB_OS  OPT_OS_PICO

#ifndef CFG_TUSB_MEM_SECTION
#define CFG_TUSB_MEM_SECTION
#endif
#ifndef CFG_TUSB_MEM_ALIGN
#define CFG_TUSB_MEM_ALIGN __attribute__((aligned(4)))
#endif

#define CFG_TUD_ENABLED 1

/* device class configuration */
#define CFG_TUD_HID      2
#define CFG_TUD_CDC      0
#define CFG_TUD_MSC      0
#define CFG_TUD_MIDI     0
#define CFG_TUD_VENDOR   0

/*
 * HID buffer sizes. The vendor interface uses full 64-byte reports in both
 * directions; the keyboard uses a small boot-protocol report.
 */
#define CFG_TUD_HID_EP_BUFSIZE    64
#define CFG_TUD_HID_EP_OUT_BUFSIZE 64

#ifdef __cplusplus
}
#endif
#endif
