# Hardware target: Waveshare RP2350-USB-A

All facts below are **[VERIFIED-DOC]** from the Waveshare wiki page, the official
schematic PDF (`https://files.waveshare.com/wiki/RP2350-USB-A/RP2350-USB-A.pdf`)
and the official demo package (`RP2350-USB-A-RGB.zip`), unless marked otherwise.

## Board identity
- MCU: **RP2350A** (A4 stepping per wiki FAQ), dual-core Arm Cortex-M33 +
  dual-core Hazard3 RISC-V, up to 150 MHz.
- Memory: 520 KB SRAM, **2 MB on-board QSPI flash** (Winbond W25Q16JVUXIQ per schematic).
- Connectors (corrected against the official pinout card and user's board):
  a **USB Type-C receptacle** (top edge) and a **USB-A receptacle** (bottom
  edge), both wired to the RP2350's native USB FS PHY (USB_DP/USB_DM pins 51/52
  through 27 Ω series resistors). USB 2.0 / 1.1 full-speed.
  - **Type-C = device/programming port.** This is where the board enumerates to
    a computer (verified live: composite HID over this port) and where BOOTSEL
    flashing happens. This is the port our firmware uses.
  - **USB-A receptacle = host port** (female; you plug peripherals *into* it).
    With the PIO-USB driver it can host flash drives etc.; it is NOT a plug for
    connecting the board to a computer, and this firmware does not use it.
- Buttons:
  - **BOOT** — wired to the flash `QSPI_SS` line. Sampled by the RP2350 ROM at
    reset to enter the USB mass-storage bootloader. It is **not readable at
    runtime** by application firmware (same as Raspberry Pi Pico 2). Do not
    design runtime "user presence" around it.
  - **RESET** — wired to `RUN` (resets the chip).
- LED: **one WS2812B ("NeoPixel") RGB LED on GPIO16** (schematic: `L1
  WS2812B-0807`, `DIN ← GPIO16`; Waveshare's official RGB demo drives it with a
  PIO program at 800 kHz). There is no plain single-color LED.
- Exposed GPIOs (official pinout image): **15 pins** —
  left edge: `5V, GND, 3V3, GP29(ADC3), GP28(ADC2), GP27(ADC1), GP26(ADC0),
  GP10, GP9`;
  right edge: `GP0, GP1, GP2, GP3, GP4, GP5, GP6, GP7, GP8`.
  Functions shown per pin: SPI0/1, I2C0/1, UART0/1, ADC, PWM, PIO.
- Programming: drag-and-drop UF2 into the `RP2350` mass-storage drive (ROM
  bootloader); SWD pads (SWCLK/SWD) on the edge.

## Toolchain
- **Raspberry Pi Pico SDK 2.x** works: Waveshare's own C demo builds the board
  with `set(PICO_BOARD pico2 CACHE STRING "Board type")` and Pico SDK 2.1.0.
  We use the same board definition (RP2350 ARM core).
- USB stack: the SDK bundles **TinyUSB**; we build a composite HID device with
  `tinyusb` via the SDK's `pico_stdio_usb`-independent TinyUSB integration
  (`pico_enable_stdio_usb(0)`; we instantiate TinyUSB ourselves).
- Arm toolchain: `arm-none-eabi-gcc` 13.x (SDK-supported "13.2.Rel1").
- Our LED status uses the WS2812 PIO program (own implementation, same 800 kHz
  protocol as the Waveshare demo).

## Design consequences for this project
| Original behavior | RP2350-USB-A adaptation | Rationale |
|---|---|---|
| BOOTSEL button = user presence (Pico boards) | BOOT is **not runtime-readable** on this board. User presence = **bridging the GP8 "presence contact" pad to GND** (internal pull-up on GP8). | [VERIFIED-DOC] schematic shows BOOT on QSPI_SS; GP8 is exposed and unused by us. Documented on-device and in the app. |
| Simple status LED | WS2812 RGB on **GP16** with distinct color patterns (idle / processing / presence-request / locked / error) | [VERIFIED-DOC] schematic + demo. |
| OTP slots typed via USB keyboard | Same: composite device exposes a boot-keyboard HID interface. | Matches documented Keyboard Interface switch behavior. |
| Device time synced by host agent | Host sends `SET_TIME` (we sync from the web app/CLI); TOTP uses it. | Matches documented "agent updates the device time automatically". |
| Reboot to BOOTSEL from app | `rom_reboot` to BOOTSEL command. | Matches Home screen behavior. |

## Pin assignment used by this firmware (RP2350-USB-A)
| GPIO | Use | Notes |
|---|---|---|
| GP16 | WS2812 status LED (PIO0 SM0) | onboard |
| GP8  | Presence contact (input, pull-up; "press" = bridge to GND) | exposed pad |
| USB  | Native RP2350 USB FS (device) | **Type-C receptacle** (verified live); USB-A receptacle is host-only, unused |
| GP0–GP7, GP9, GP10, GP26–GP29 | free (exposed) | available for future features |

Note: GP0/GP1 are also the PIO-USB default D+/D− in Waveshare's host demo;
we do not use PIO-USB, so those pins remain free.
