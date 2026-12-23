# KeyFob

A clean-room USB security-key firmware and companion apps for the
**Waveshare RP2350-USB-A** board, implementing the management surface observed
in the PicoKeys desktop app (device info, commissioning, OTP/challenge-response
slots, OATH accounts, reset) under an original design. It reproduces observed
*functionality* only — no PicoKeys branding, assets, or source code.

- **Firmware** — C, Pico SDK 2.x + TinyUSB, composite USB device:
  vendor HID (management) + HID keyboard (typing OTPs).
- **Web app** — `webapp/`, a single-page WebHID manager (no server, no install;
  Chromium-based browsers only).
- **Host CLI** — `host/keyfobctl.py`, a Python management tool.
- **Protocol** — KFP v1, an original vendor-HID protocol specified in
  `docs/protocol.md`; the firmware (`common/keyfob_protocol.h`), web app
  (`webapp/app.js`) and CLI implement it independently.

## Feature inventory

| Feature | Firmware | Web app | CLI |
|---|---|---|---|
| Device info (name, serial, VID/PID, firmware version) | ✔ | ✔ | ✔ |
| Commissioning: set device name, LED, presence, keyboard flags | ✔ | ✔ | ✔ |
| LED brightness (0–15) and steady-color config | ✔ | ✔ | ✔ |
| Presence timeout config (GP8 pad, 5–60 s) | ✔ | ✔ | ✔ |
| Keyboard-interface on/off config | ✔ | ✔ | ✔ |
| User PIN (set, verify/unlock, change, lock) | ✔ | ✔ | ✔ |
| 4 configurable slots — password / HOTP / HMAC-challenge-response | ✔ | ✔ | ✔ |
| Slot readback (config returned, secrets never) | ✔ | ✔ | ✔ |
| Typing a slot (password text or HOTP code) over HID keyboard, optional touch requirement | ✔ | ✔ (trigger) | ✔ (trigger) |
| Challenge/response: host sends challenge, device returns HMAC; CLI verifies against a host-side key copy | ✔ | — | ✔ |
| Up to 16 OATH accounts (TOTP/HOTP, SHA-1/SHA-256, 6–8 digits, configurable period) | ✔ | ✔ | ✔ |
| On-device clock with host time sync (for TOTP) | ✔ | ✔ | ✔ |
| Reboot to BOOTSEL | ✔ | ✔ | ✔ |
| Factory reset | ✔ | ✔ | ✔ |
| Status LED codes (boot, idle, presence, error) on WS2812 RGB LED | ✔ | — | — |

Not implemented (deliberate scope decision, see *Limitations*): FIDO2/CTAP2,
OpenPGP, PKCS#11 — the original project's crypto-token firmwares.

## Repository layout

```text
keyfob/
├── README.md                 this file
├── docs/
│   ├── findings.md           REA notes on picokeys.com (verified/inferred labels)
│   ├── hardware.md           Waveshare RP2350-USB-A research + pin decisions
│   └── protocol.md           KFP v1 protocol specification (canonical)
├── common/
│   └── keyfob_protocol.h     canonical protocol constants/structs (shared by firmware)
├── firmware/
│   ├── CMakeLists.txt
│   ├── pico_sdk_import.cmake
│   └── src/
│       ├── main.c            init loop, USB tasks
│       ├── proto.c           KFP v1 command dispatcher (vendor HID interface)
│       ├── usb_descriptors.c/.h, tusb_config.h   composite HID descriptors
│       ├── store.h/.c        flash persistence (two 4 KB banks, last sectors)
│       ├── crypto/           sha256, sha1, hmac (self-contained, no SDK crypto)
│       ├── otp.h/.c          HOTP / TOTP / HMAC-chalresp
│       ├── typing.h/.c       HID keyboard typing of OTPs
│       ├── presence.h/.c     GP8-to-GND presence detection
│       ├── led.h/.c          WS2812 status LED patterns
│       └── ws2812.pio, ws2812_init.c/.h
├── webapp/
│   ├── index.html, style.css, app.js     WebHID manager (open index.html)
│   └── hidtest.html          standalone WebHID visibility test (read-only)
├── desktop/
│   ├── main.js, preload.js, package.json Electron wrapper (npm start / npm run dist)
│   └── dist/                 build output: "KeyFob Manager 1.0.0.exe" (portable)
├── host/
│   └── keyfobctl.py          Python CLI (`pip install hid`)
└── tests/
    ├── run_all.sh            runs the whole host-side suite (see *Testing*)
    ├── host_test/
    │   ├── main.c            RFC vector tests for crypto + OTP (runs on PC)
    │   └── store_test.c      flash persistence tests, emulated flash (runs on PC)
    ├── test_keyfobctl.py     Python unit tests for the CLI payload builders
    ├── check_firmware.sh     compile check of all firmware sources (stub SDK)
    └── pico_stub/            minimal SDK/TinyUSB stub headers for the checks
├── .github/workflows/ci.yml  runs tests/run_all.sh on every push and PR
```

## Hardware target and pin map

Researched from the Waveshare wiki, schematic PDF, and demo code for the
RP2350-USB-A (details and sources in `docs/hardware.md`):

| Function | Resource | Notes |
|---|---|---|
| Board target | `pico2` (RP2350A) | Waveshare's own demos build with this board definition |
| USB device | **Type-C receptacle** (device/programming port), native USB | verified live; the USB-A receptacle is host-only and unused |
| Presence input | **GP8** | The BOOT button sits on QSPI_SS and is not runtime-readable, so presence = bridge the exposed GP8 pad to any GND. Active-low, internal pull-up. |
| Status LED | **GP16** | On-board WS2812 RGB LED |
| Config storage | last two 4 KB flash sectors at `0x1FE000` | Two-bank scheme with commit/cancel; survives power loss |

All other exposed GPIOs (GP0–GP10, GP26–GP29) are left free.

## Build (firmware)

Requirements: CMake ≥ 3.13, GCC for ARM embedded (`arm-none-eabi-gcc`),
Python 3, and the [Raspberry Pi Pico SDK 2.x](https://github.com/raspberrypi/pico-sdk).
TinyUSB is fetched automatically by the SDK.

```bash
cd firmware
cmake -B build -DPICO_SDK_PATH=/path/to/pico-sdk -DPICO_BOARD=pico2
cmake --build build
```

Output: `build/keyfob.uf2`.

The host-side suite (`tests/run_all.sh`) compiles every firmware source against
stub SDK headers and runs the portable logic (crypto, OTP, persistence) on the
PC. The ARM cross-compile itself needs the Pico SDK toolchain — see
*Verification status*.

## Testing (host side)

Everything that does not need the board or an ARM toolchain runs on a PC:

```bash
tests/run_all.sh              # default compiler: gcc; pass another as $1, e.g. "zig cc"
```

It runs five stages:

1. **Crypto + OTP RFC vectors** — `tests/host_test/main.c`: SHA-256/SHA-1,
   HMAC RFC 4231/2202, HOTP RFC 4226, TOTP RFC 6238 (SHA-1 and SHA-256), and
   in-place hashing (used by PIN stretching). 28 checks.
2. **Flash persistence** — `tests/host_test/store_test.c` executes the real
   `store.c` against an emulated 2 MiB flash: default install, commit bank
   alternation, newest-generation-wins after reboot (regression test), CRC
   corruption fallback and self-heal. 21 checks. It also asserts the packed
   protocol struct sizes (40/73/109 bytes) shared with the host apps.
3. **Firmware compile check** — all 12 firmware sources compiled with
   `-Wall -Wextra` against the stub SDK headers in `tests/pico_stub/`
   (`tests/check_firmware.sh`).
4. **JS syntax** — `node --check` on the web app and the desktop wrapper.
5. **CLI** — `py_compile` plus unit tests (`tests/test_keyfobctl.py`): payload
   layouts, secret parsing, and CLI↔C-header command/status constant sync.
   16 tests.

Set `PYTHON`/`NODE` to override the interpreter names (useful on Windows).
GitHub Actions (`.github/workflows/ci.yml`) runs the same suite on every push
and pull request.

## Flash

1. Hold **BOOT** on the RP2350-USB-A, plug it into USB, release BOOT.
2. A drive named `RP2350` appears.
3. Copy `keyfob.uf2` onto it. The device reboots into KeyFob.

On first boot the device enumerates with name "KeyFob", VID `0x1234`,
PID `0x4001` (USB-IF test-range IDs; change in `usb_descriptors.c` if needed).

## Usage — web app

Open `webapp/index.html` in a Chromium-based browser (Chrome, Edge, Brave;
WebHID is not in Firefox/Safari). Click **Connect**, pick "KeyFob" from the
chooser. Tabs:

- **Home** — device info, memory info, device time (+ sync), recovery
  (reboot to BOOTSEL).
- **Configuration** — device name, LED brightness/steady mode, presence
  timeout, keyboard-interface toggle, apply/reset, state view.
- **Security** — set PIN (first-time only), change PIN, verify & unlock, lock,
  factory reset.
- **Slots** — view the 4 slots; add/update a slot as password, HOTP or
  challenge-response (hex or base32 secret, counter, touch toggle); "Type"
  triggers typing over the keyboard interface.
- **OATH** — list up to 16 accounts; add (TOTP/HOTP, SHA-1/SHA-256, 6–8
  digits, period) and delete; compute all current codes.
- **Log** — protocol trace.

## Usage — desktop app

`desktop/dist/KeyFob Manager 1.0.0.exe` is a portable Windows build (Electron,
no installation — just run it). It loads the same manager UI and grants the
WebHID permission automatically. Rebuild with:

```bash
cd desktop
npm install
npm run dist
```

Note: Electron's binary download is blocked on some setups
(`ELECTRON_SKIP_BINARY_DOWNLOAD`); if `npm install` leaves
`node_modules/electron/dist` empty, extract the cached zip manually (see the
session log for the working PowerShell `Expand-Archive` recipe).

## Usage — Python CLI

```bash
pip install hid
python host/keyfobctl.py info
python host/keyfobctl.py state
python host/keyfobctl.py sync-time

# slots: password / hotp / chalresp, secret as hex or base32
python host/keyfobctl.py slot-set 1 hotp JBSWY3DPEHPK3PXP --counter 0
python host/keyfobctl.py slot 1
python host/keyfobctl.py slot-type 1            # type the HOTP code via keyboard
python host/keyfobctl.py chalresp 2 0011223344 <key-hex-copy>   # verifies locally

# OATH accounts (TOTP/HOTP)
python host/keyfobctl.py oath-add GitHub JBSWY3DPEHPK3PXP --sha256 --digits 6
python host/keyfobctl.py oath-list
python host/keyfobctl.py oath-code GitHub
python host/keyfobctl.py oath-del GitHub

# config, PIN, recovery
python host/keyfobctl.py set-config --name "MyKey" --brightness 8 --timeout 15
python host/keyfobctl.py set-pin 123456
python host/keyfobctl.py unlock 123456
python host/keyfobctl.py change-pin 123456 654321
python host/keyfobctl.py lock
python host/keyfobctl.py factory-reset          # requires touch (GP8 to GND)
python host/keyfobctl.py bootsel
```

On Windows no extra driver is needed (HID). On Linux, add a udev rule granting
your user access to the device, e.g. in
`/etc/udev/rules.d/70-keyfob.rules`:

```
SUBSYSTEM=="hidraw", ATTRS{idVendor}=="1234", ATTRS{idProduct}=="4001", MODE="0660", GROUP="plugdev"
```

then `sudo udevadm control --reload && sudo udevadm trigger`.

## Verification status

**Host-side (reproducible anywhere — see *Testing*):** all stages of
`tests/run_all.sh` pass: 28 crypto/OTP RFC-vector checks, 21 flash-persistence
checks (including the bank-selection regression test), all 12 firmware sources
compile clean with `-Wall -Wextra` against the stub SDK headers, JS syntax
checks pass, and the 16 Python unit tests pass. The same suite runs in GitHub
Actions on every push and pull request.

**Previously verified on hardware** (Waveshare RP2350-USB-A, before the host-side
suite existed): USB enumeration as a composite device VID_1234/PID_4001 (MI_00
vendor HID + MI_01 keyboard, serial from flash ID) and read-only protocol
round-trips (`ping`, `info`, `state`, `config`, `slot 0..3`, `oath-list`) via
`host/keyfobctl.py`.

**Not verified in this environment:** the ARM cross-compile (`cmake --build` with
the Pico SDK — link-level SDK issues would surface there; `hardware_flash`,
`hardware_watchdog` and `hardware_sync` are now linked explicitly), and on-board
LED patterns, persistence across replug, typing, presence and PIN flows. Follow
the *Hardware test plan* below with the board.

## Limitations and assumptions

1. **No FIDO2/CTAP2, OpenPGP, or PKCS#11.** The original PicoKeys devices run
   three firmwares implementing full token standards. Reimplementing CTAP2
   was out of scope for a verifiable deliverable; KeyFob implements the
   management/OTP surface that could be verified from documentation.
2. **Windows hidapi quirks:** writes need an explicit `0x00` report-id prefix
   and reads prepend a report-id byte even for unnumbered reports;
   `keyfobctl.py` handles both.
3. **No hardware was exercised for LED patterns, persistence, typing,
   presence, or PIN flows yet** — enumeration and read-only protocol commands
   were verified live on the Waveshare board; the rest is covered by the
   hardware test plan below.
4. **Presence is a pad bridge, not a button**: the BOOT button shares
   QSPI_SS with flash and cannot be read at runtime. Touching GP8 to GND is
   the substitute. Wash your hands and don't be weird about it.
5. **Slot readback never returns secrets** — intentional, mirroring the
   original app's behavior. Losing a secret means re-entering it.
6. **Challenge/response is host-verified HMAC**: the firmware computes and
   returns HMAC-SHA1/SHA256 of the challenge; the host compares. There is no
   on-device signature enforcement.
7. VID/PID are fixed at compile time (`0x1234`/`0x4001`, USB-IF test IDs);
   unlike the original app there is **no runtime VID/PID commissioning** —
   change `VID`/`PID` in `firmware/src/usb_descriptors.c` and rebuild.
8. The web app and CLI implement KFP v1 per `docs/protocol.md` and are covered
   by host-side tests (layout/constants cross-checks); the CLI's read-only
   round-trips were verified on the board (see *Verification status*), but the
   web app has not been exercised end-to-end against hardware.

## Hardware test plan (once you have the board)

1. **Build & flash** — follow *Build* and *Flash* above; confirm `keyfob.uf2`
   is produced with zero errors and the device enumerates as "KeyFob"
   (`Device Manager` → HID devices, or `python host/keyfobctl.py info`).
2. **Status LED** — verify the boot pattern plays on the WS2812 and the LED
   shows the idle pattern afterwards.
3. **Protocol smoke** — `python host/keyfobctl.py info` twice: identical
   serial both times; `slots` shows 4 disabled slots.
4. **Persistence** — set a slot and a config change, unplug, replug, confirm
   they survived.
5. **Presence** — set presence timeout 10 s; bridge GP8 to GND and observe
   the presence LED pattern within the window.
6. **Typing** — configure slot 1 as HOTP with a known secret, open a text
   editor, run `python host/keyfobctl.py slot-type 1`, confirm the 6-digit
   code is typed and matches an independent HOTP computation.
7. **Challenge/response** — `python host/keyfobctl.py chalresp 2 <hex> <key>`
   and confirm it reports a verified HMAC match.
8. **OATH** — add an account with a known secret, run
   `python host/keyfobctl.py oath-code <label>` within the period, compare
   against an independent TOTP generator.
9. **PIN** — set, unlock, change, lock; confirm a wrong PIN is rejected.
10. **Reset paths** — `bootsel` puts the device back on the `RP2350` drive;
    `factory-reset` (with touch) clears slots/config and the device
    re-enumerates with defaults.
11. **Web app** — repeat 3–10 from `webapp/index.html` in Chrome/Edge.

## Docs

- `docs/findings.md` — what was observed on picokeys.com, labeled
  VERIFIED-DOC / INFERRED / NOT OBSERVED.
- `docs/hardware.md` — Waveshare RP2350-USB-A research, schematic-derived pin
  facts, toolchain choice rationale.
- `docs/protocol.md` — full KFP v1 spec: framing, command table, status codes.

## License

GPL-3.0 — see [LICENSE](LICENSE). This is an independent clean-room project; it
contains no code, assets, or branding from PicoKeys.
