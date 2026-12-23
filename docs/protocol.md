# KeyFob vendor protocol (KFP) v1

Original, minimal protocol reproducing the observed management workflows.
It is deliberately simple, host-verifiable, and independent of any vendor
protocol. Three implementations share it (keep them in sync):

- firmware: `common/keyfob_protocol.h` (C header, canonical)
- web app: `webapp/app.js` (`PROTO` object)
- CLI: `host/keyfobctl.py`

## Transport
USB HID, vendor-defined collection:

- Usage page `0xFF60`, usage `0x61`.
- Report size 64 bytes, both directions (IN EP + OUT EP, no report ID).

### Framing (every 64-byte report)
```
offset 0..3   CID   channel, little-endian. Only 0xFFFFFFFF used for now.
offset 4      SEQ   sequence + flags. bit7 (0x80) = first (init) report of a
                    message; otherwise continuation. Sequence counts messages.
offset 5..63  DATA  59 payload bytes (padding after end of message is zero).
```
A message = `CMD(1) | LEN(2, LE) | PAYLOAD(LEN)`, max total 2048 bytes.
A **response** reuses the same shape: its first byte is the `STATUS` code
instead of a command, followed by response data.

## Commands

| CMD | Name | Request payload | Response payload (after status) |
|----|------|-----------------|--------------------------------|
| 0x01 | PING | arbitrary (≤512) | echo of request payload |
| 0x02 | INFO | — | `u16 proto_ver, u16 fw_ver, char product[16], char platform[8], char serial_hex[16], u32 flags` |
| 0x03 | MEMORY | — | `u32 total, u32 used, u32 free, u32 files` (bytes; files = stored records) |
| 0x04 | REBOOT | — | OK is streamed first; the device reboots ~100 ms later |
| 0x05 | REBOOT_BOOTSEL | — | OK is streamed first; the device reboots to the USB bootloader ~100 ms later |
| 0x06 | SET_TIME | `u64 unix_seconds` | — |
| 0x07 | GET_TIME | — | `u64 unix_seconds` |
| 0x08 | GET_CONFIG | — | Config (below) |
| 0x09 | SET_CONFIG | Config (masked by `present_mask`) | — |
| 0x0A | GET_STATE | — | `u8 locked, u8 pin_set, u8 retries_left, u8 slot_types[4], u8 oath_count, u8 touching` |
| 0x0B | PIN_SET | `char pin[4..64]` (NUL-terminated; fails if a PIN exists) | — |
| 0x0C | PIN_CHANGE | `char old_pin[] 0x00 char new_pin[]` | — (`ERR_NO_PIN` if no PIN is set) |
| 0x0D | PIN_VERIFY | `char pin[]` | — (`ERR_NO_PIN` if no PIN is set; does not count a failed attempt in that case) |
| 0x0E | LOCK | — | — |
| 0x0F | SLOT_GET | `u8 index` | Slot (below) |
| 0x10 | SLOT_SET | Slot | — (overwrites; secret never readable afterwards) |
| 0x11 | SLOT_CLEAR | `u8 index` | — |
| 0x12 | SLOT_TYPE | `u8 index` | — (types static password / HOTP via keyboard; needs keyboard interface + touch per slot config) |
| 0x13 | CHALRESP | `u8 index, u8 touch, u8 rfu[2], u8 challenge[1..128]` | `u8 response[32]` (HMAC-SHA256, host verifies) |
| 0x14 | OATH_LIST | — | `u8 count`, then count × OathEntry |
| 0x15 | OATH_ADD | OathEntry | — |
| 0x16 | OATH_DEL | `char label[] 0` | — |
| 0x17 | OATH_CODE | `char label[] 0` | `u8 kind (0=totp,1=hotp)`, then `char code[]` (ASCII digits, NUL not included) |
| 0x1A | FACTORY_RESET | `u8 confirm` (0x5A) + touch required | — (erases PIN, slots, OATH, config) |

### Config struct (fixed layout, little-endian)
```
u32 present_mask      bit0 brightness, bit1 flags, bit2 presence_timeout, bit3 name
u8  led_brightness    0..15 (WS2812 intensity scale)
u8  flags             bit0: led_steady (no idle blink)
                      bit1: typing_requires_touch
                      bit2: keyboard_interface_enabled (mirrors the observed
                            "Keyboard Interface" switch; when off, keyboard
                            slot actions report ERR_KEYBOARD; chalresp and
                            OATH codes still work)
u8  presence_timeout  seconds (1..60)
u8  rfu
char name[32]         NUL-terminated device name (product string override source)
```
Total: **40 bytes**.

### Slot struct (fixed layout, little-endian)
```
u8  index             0..3
u8  type              0 empty, 1 static password, 2 HOTP, 3 challenge-response
u8  require_touch     0/1
u8  rfu
u32 counter           HOTP counter (0 for others)
u8  secret_len        ≤64
u8  secret[64]        static: password bytes; HOTP: ≥16 bytes; chalresp: 32
```
Total: **73 bytes**. `SLOT_GET` never returns the secret: `secret_len` and
`secret` are zeroed.

### OathEntry (fixed layout, little-endian)
```
char label[32]        NUL-terminated, unique
u8  kind              0 = TOTP, 1 = HOTP
u8  algo              0 = SHA1, 1 = SHA256
u8  digits            6..8
u8  period            TOTP seconds (usually 30); unused for HOTP
u64 counter           HOTP counter (device increments after each code)
u8  secret_len        ≤64
u8  secret[64]
```
Total: **109 bytes**.

## Status codes
```
0x00 OK
0x01 ERR_INVALID       invalid command or argument
0x02 ERR_LENGTH        payload length wrong
0x03 ERR_PIN_REQUIRED  management action while locked
0x04 ERR_PIN_INVALID   wrong PIN (next byte of response = retries left)
0x05 ERR_PIN_EXISTS    PIN already set
0x06 ERR_NO_PIN        no PIN set but one required
0x07 ERR_BUSY          device busy (touch in progress)
0x08 ERR_TOUCH_TIMEOUT presence contact not touched within timeout
0x09 ERR_NO_SLOT       slot empty or OATH label unknown
0x0A ERR_FULL          OATH list full
0x0B ERR_STORAGE       flash write failed
0x0C ERR_KEYBOARD      keyboard interface disabled / typing unsupported
0x7F ERR_INTERNAL
```

## Security model
- PIN is stored only as `SHA256(salt16 ‖ pin)` iterated 2000× with a random salt;
  hash comparison is constant-time.
- `GET_STATE.locked` means "a PIN is set AND this session is not unlocked yet".
  A device with **no PIN configured is open for management** (`pin_set = 0`).
- `PIN_VERIFY`/`PIN_CHANGE` on a device with no PIN return `ERR_NO_PIN` and do
  not consume retry attempts.
- Wrong-PIN attempts decrement a counter (start 8). At 0 the device is
  **locked**; only `FACTORY_RESET` (with physical touch) restores it by wiping
  secrets.
- Successful verify restores the counter.
- Slot/OATH secrets are never returned after being written.
- CHALRESP response = `HMAC-SHA256(slot_secret, challenge)`; the host keeps a
  copy of the secret and verifies (documented app model: "the device does not
  decide whether authentication succeeds").
- Physical presence = bridging the GP8 contact to GND (see hardware.md); used
  by CHALRESP `touch=1`, typing with `require_touch`, and FACTORY_RESET.
- No transport encryption: the link is a direct USB HID hop, as with the
  documented app; a host compromise can drive an unlocked device (documented
  limitation of the original too).
