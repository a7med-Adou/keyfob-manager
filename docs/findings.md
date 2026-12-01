# REA findings — picokeys.com and the PicoKey App

Date of analysis: 2026-12-01 (site content dates up to 2026-11-16).
Method: public web pages only. No authentication was bypassed, no private data
accessed, no security control defeated. The vendor firmware source is AGPLv3
but was **not** copied; everything below is reproduced from observed/documented
behavior in clean-room form.

## Evidence sources actually consulted

| Source | What was taken from it |
|---|---|
| https://www.picokeys.com/ (landing) | Product family: Pico HSM, Pico Fido, Pico OpenPGP; AGPLv3 Community Edition; RP2040/RP2350/ESP32-S3 targets |
| https://www.picokeys.com/getting-started/ | Flashing flow (BOOTSEL → mount `RPI-RP2`/`RP2350` → copy `.uf2`), commissioning concept, default VID/PID `FEFF:FCFD` for self-builds |
| https://www.picokeys.com/picokey-app/ | PicoKey App 2.4 feature list (HSM/FIDO/OpenPGP sections, commissioning, ESP flashing, agent) |
| https://www.picokeys.com/pico-fido/, `/pico-hsm/`, `/pico-openpgp/` | Advertised feature lists (CTAP 2.3, U2F, OTP slots, PKCS#11, CCID, PIV…) |
| https://docs.picokeys.com/ (sitemap fetched; 13 pages read in full) | Operational behavior of device + app (details below) |
| https://www.waveshare.com/wiki/RP2350-USB-A (HTML + official schematic PDF + official demo ZIP + official pinout image) | Board facts (see hardware.md) |

## What could NOT be observed (labeled explicitly)

- **No interactive session with the real app was possible.** The web app at
  `flasher.picokeys.com` / `app.picokeys.com` refused automated access (site
  policy), and `browser.read` is unavailable on this host. Everything about the
  app therefore comes from the vendor's own documentation pages, not from
  clicking through the UI.
- **No PicoKeys hardware was attached to this machine**, so no device dialog,
  LED pattern, PIN flow or slot write was exercised. Device-side behavior below
  is documented behavior, not observed execution.
- The **wire protocol between app and device was not captured** (no device, no
  traffic). The protocol of our implementation is therefore an original design
  that reproduces the *workflows*, not the bytes. Nothing below should be read
  as "the PicoKeys protocol".
- Desktop app internals (Qt/Python packaging, agent) were not inspected.

## Feature inventory (documented behavior, cross-checked across docs pages)

### Device roles / firmware families
- One physical device, three firmware roles: **Pico HSM** (PKCS#11/OCCD), **Pico
  Fido** (CTAP2.3/CTAP1.2/U2F authenticator), **Pico OpenPGP** (OpenPGP card + PIV).
- Firmware is flashed as a `.uf2` onto RP2040/RP2350 boards via BOOTSEL mass
  storage; ESP32-S3 boards are flashed from a browser app via Web Serial.

### App: Home screen (docs.picokeys.com/picokeyapp/home/)
- Shows when connected: Type (`PICOKEY`), Connection mode (e.g. `RESCUE`),
  Product, Platform (e.g. `RP2350`), firmware Version, Serial number, Board
  status (Registered / Not registered), Board model.
- "Device detected" green indicator = app can talk to the device.
- **Memory Info**: free / used / total memory, number of files, filesystem size,
  firmware size.
- **Reboot to BOOTSEL** button; status bar shows online/offline, recovery state,
  and current device time. Device time is normally synced by a helper "agent".

### App: Configuration screen (…/picokeyapp/configuration/)
- Vendor / USB identity: vendor preset or custom VID:PID (hex); product string
  follows the preset.
- Timeouts & LED: **presence button timeout (s)**, **LED brightness 0–15**,
  **LED dimmable**, **power cycle on reset**, **LED steady (no blink)**.
- Advanced: enable secp256k1.
- **Commission device** button applies config persistently; warns that it
  writes persistent state. Requires prior board registration (licensing, not
  reproduced in our implementation).

### App: Firmware screen (…/picokeyapp/firmware/)
- Updates are explicit user actions; device is put into BOOTSEL/RESCUE via the
  Home button or manually; user picks a local firmware file; progress shown;
  optional "wipe entire flash" checkbox. Board reboots after update.

### App: FIDO dashboard (…/picokeyapp/fido/dashboard/)
- Shows AAGUID, max credBlob size, largeBlob count/usage, supported options and
  extensions (active ones highlighted green).
- **Keyboard Interface switch**: enables/disables the USB keyboard interface
  used by OTP slots; when off, slots 1–4 keyboard actions (static password,
  HOTP, Yubico OTP) are disabled, **challenge-response stays available**.

### App: FIDO slots (…/picofido/slots-otp/, …/fido/slots/chalresp/)
- 4 slots, each independently configured as one of: **static password**, **HOTP**,
  **Yubico OTP**, **challenge-response**.
- Activation: press the device button 1–4 times for slots 1–4 (physical interface).
- Static password / HOTP / Yubico OTP "type" their output through the USB
  keyboard interface; **challenge-response does not type** — it takes a
  host-supplied challenge and returns a response the *host* verifies.
- Challenge-response slot config: secret key (never returned in plaintext after
  config), optional **require touch**; saving overwrites the slot.

### App: FIDO PIN and vendor User PIN (…/fido/user-pin/)
- Standard FIDO PIN semantics: set before enrolling credentials; UV-gated
  operations prompt for it; retries limited.
- Vendor extension (not reproduced): second "User PIN" context with a
  permission mask (create credentials, credential management, authentication,
  large blob write, authenticator config, persistent management, reset).
  Admin context has full rights; device defaults to User context on connect
  when enabled.

### Passkeys / WebAuthn (…/picofido/passkeys/)
- CTAP over HID; registration/authentication with physical confirmation;
  resident credential listing/deletion from the app; extensions advertised:
  credProtect, credBlob, largeBlob, hmac-secret, minPinLength, UVM, etc.

### Workflows that define the "shape" of a managed key (our implementation targets)
1. Flash `.uf2` (BOOTSEL) → device enumerates, LED reaches idle state.
2. Host detects device, reads identity (product/platform/version/serial) and
   memory info.
3. Set/verify a PIN (with retry counting) to gate management actions.
4. Configure persistent settings (LED brightness/steady, presence timeout, name).
5. Configure OTP/challenge-response slots; trigger typed output physically;
   run host-driven challenge-response with optional touch.
6. Manage OATH accounts (list/add/delete, compute HOTP/TOTP codes).
7. Reboot to BOOTSEL for updates; factory-reset as destructive recovery.
8. LED status codes communicate idle/processing/presence-request/error/locked.

## Verification status legend used in this repo
- **[VERIFIED-DOC]**: taken from vendor docs/wiki/schematic (source cited).
- **[INFERRED]**: reasonable inference, not directly documented.
- **[NOT OBSERVED]**: could not be exercised here; stated rather than guessed.
