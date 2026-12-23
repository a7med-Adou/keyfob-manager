#!/usr/bin/env python3
"""
keyfobctl.py - host CLI for the KeyFob device (KFP v1 over WebHID-style HID).

Requires: pip install hid  (Python bindings for hidapi)

Protocol mirrors common/keyfob_protocol.h and webapp/app.js.
The chalresp command also demonstrates the documented verification model:
the host keeps a copy of the slot key and verifies the response itself.
"""
import argparse
import base64
import hmac
import hashlib
import json
import struct
import sys
import time

try:
    import hid  # noqa: F401  (imported lazily; only needed to open a device)
    HID_AVAILABLE = True
except ImportError:
    HID_AVAILABLE = False

# ---------------------------------------------------------------- protocol --
USAGE_PAGE = 0xFF60
USAGE = 0x61
REPORT = 64
PAYLOAD = 59
CID = 0xFFFFFFFF
SEQ_INIT = 0x80

CMD = {
    "PING": 0x01, "INFO": 0x02, "MEMORY": 0x03, "REBOOT": 0x04,
    "REBOOT_BOOTSEL": 0x05, "SET_TIME": 0x06, "GET_TIME": 0x07,
    "GET_CONFIG": 0x08, "SET_CONFIG": 0x09, "GET_STATE": 0x0A,
    "PIN_SET": 0x0B, "PIN_CHANGE": 0x0C, "PIN_VERIFY": 0x0D, "LOCK": 0x0E,
    "SLOT_GET": 0x0F, "SLOT_SET": 0x10, "SLOT_CLEAR": 0x11, "SLOT_TYPE": 0x12,
    "CHALRESP": 0x13, "OATH_LIST": 0x14, "OATH_ADD": 0x15, "OATH_DEL": 0x16,
    "OATH_CODE": 0x17, "FACTORY_RESET": 0x1A,
}

STATUS = {
    0x00: "OK", 0x01: "invalid command", 0x02: "bad length",
    0x03: "PIN required (locked)", 0x04: "wrong PIN", 0x05: "PIN already set",
    0x06: "no PIN set", 0x07: "device busy", 0x08: "touch timeout",
    0x09: "no slot / unknown account", 0x0A: "list full",
    0x0B: "storage error", 0x0C: "keyboard interface disabled",
    0x7F: "internal error",
}

CONFIG_SIZE = 40   # packed kfp_config_t
SLOT_SIZE = 73     # packed kfp_slot_t: 4x u8 + u32 counter + u8 len + secret[64]
OATH_SIZE = 109    # packed kfp_oath_t: label[32] + 4x u8 + u64 counter + u8 len + secret[64]
NAME_MAX = 32
LABEL_MAX = 32
SECRET_MAX = 64

CID_BYTES = struct.pack("<I", CID)


def status_text(code: int) -> str:
    return STATUS.get(code, f"status 0x{code:02x}")


def parse_secret(s: str) -> bytes:
    """Hex or Base32 (RFC 4648) secret."""
    s = s.strip()
    if all(c in "0123456789abcdefABCDEF" for c in s) and len(s) % 2 == 0 and s:
        return bytes.fromhex(s)
    pad = "=" * (-len(s) % 8)
    return base64.b32decode(s.upper() + pad)


# ------------------------------------------------------- payload builders --
# Pure functions (no I/O) so tests/test_keyfobctl.py can verify the wire
# layouts against the packed C structs without a device.

def build_config_payload(*, mask: int, brightness: int = 0, flags: int = 0,
                         presence_timeout: int = 0, name: bytes = b"") -> bytes:
    assert len(name) <= NAME_MAX
    return struct.pack("<IBBBB", mask, brightness, flags, presence_timeout, 0) \
        + name.ljust(NAME_MAX, b"\x00")


def build_slot_payload(index: int, stype: int, secret: bytes,
                       require_touch: bool = False, counter: int = 0) -> bytes:
    if len(secret) > SECRET_MAX:
        raise ValueError("secret too long (max 64 bytes)")
    payload = struct.pack("<BBBB", index, stype, 1 if require_touch else 0, 0)
    payload += struct.pack("<I", counter)
    payload += bytes([len(secret)]) + secret.ljust(SECRET_MAX, b"\x00")
    assert len(payload) == SLOT_SIZE
    return payload


def build_oath_payload(label: str, kind: int, algo: int, digits: int, period: int,
                       counter: int, secret: bytes) -> bytes:
    if len(secret) > SECRET_MAX:
        raise ValueError("secret too long (max 64 bytes)")
    payload = label.encode()[:LABEL_MAX - 1].ljust(LABEL_MAX, b"\x00")
    payload += bytes([kind, algo, digits, period])
    payload += struct.pack("<Q", counter)
    payload += bytes([len(secret)]) + secret.ljust(SECRET_MAX, b"\x00")
    assert len(payload) == OATH_SIZE
    return payload


# ---------------------------------------------------------------- transport --
class KeyFob:
    def __init__(self, path=None, vid=None, pid=None):
        if not HID_AVAILABLE:
            raise SystemExit("error: the 'hid' package is required:  pip install hid")
        self.dev = hid.device()
        opened = False
        for d in hid.enumerate():
            if (vid and pid and d["vendor_id"] == vid and d["product_id"] == pid) \
                    or (d.get("usage_page") == USAGE_PAGE and d.get("usage") == USAGE) \
                    or (d.get("usage_page") == 0xFF00 + 0x60 and d.get("usage") == USAGE):
                self.dev.open_path(d["path"])
                opened = True
                print(f"opened: {d['product_string']} (serial {d['serial_number']})")
                break
        if not opened:
            # fall back: open the first device from our vendor page list
            candidates = [d for d in hid.enumerate()
                          if (d["usage_page"] & 0xFFFF) == USAGE_PAGE]
            if not candidates:
                raise SystemExit("no KeyFob device found (check connection/permissions)")
            self.dev.open_path(candidates[0]["path"])
            print(f"opened: {candidates[0]['product_string']}")
        self.seq = 0

    def _send_report(self, report: bytes):
        # Windows hidapi requires an explicit leading report-id byte;
        # our reports are unnumbered, so it must be 0x00.
        self.dev.write(b"\x00" + report)

    def command(self, cmd: int, payload: bytes = b"", timeout_ms: int = 35000) -> bytes:
        """Send a command, return response payload (after status)."""
        msg = struct.pack("<BH", cmd, len(payload)) + payload
        seq = self.seq & 0x7F
        self.seq += 1
        for off in range(0, max(len(msg), 1), PAYLOAD):
            report = bytearray(REPORT)
            struct.pack_into("<I", report, 0, CID)
            report[4] = (SEQ_INIT | seq) if off == 0 else seq
            chunk = msg[off:off + PAYLOAD]
            report[5:5 + len(chunk)] = chunk
            self._send_report(bytes(report))
            if off + PAYLOAD >= len(msg):
                break

        rx = b""
        expect = None
        deadline = time.time() + timeout_ms / 1000
        while time.time() < deadline:
            # Read REPORT+1: on Windows hidapi prepends a report-ID byte (0x00)
            # even for devices without report IDs, yielding 65 bytes.
            data = bytes(self.dev.read(REPORT + 1, timeout_ms=max(1, int((deadline - time.time()) * 1000))))
            if not data:
                continue
            if len(data) >= 5 and data[0] == 0 and data[1:5] == CID_BYTES:
                data = data[1:]          # strip the Windows report-ID byte
            if len(data) < 5 or data[0:4] != CID_BYTES:
                continue                 # unrelated report: ignore
            seq_r = data[4]
            body = data[5:REPORT]
            if seq_r & SEQ_INIT:
                expect = 3 + struct.unpack("<H", body[1:3])[0]
                rx = bytes(body[:expect])
            else:
                rx += body[:max(0, expect - len(rx))]
            if expect is not None and len(rx) >= expect:
                status = rx[0]
                if status != 0:
                    extra = rx[3:4]
                    suffix = f" (retries left: {extra[0]})" if extra and status == 0x04 else ""
                    raise RuntimeError(f"device error: {status_text(status)}{suffix}")
                return rx[3:]
        raise TimeoutError("no response from device")

    # -- helpers ----------------------------------------------------------
    def info(self) -> dict:
        d = self.command(CMD["INFO"])
        return {
            "proto": struct.unpack_from("<H", d, 0)[0],
            "fw": struct.unpack_from("<H", d, 2)[0],
            "product": d[4:20].split(b"\x00")[0].decode(),
            "platform": d[20:28].split(b"\x00")[0].decode(),
            "serial": d[28:44].decode(),
            "pin_set": bool(struct.unpack_from("<I", d, 44)[0] & 1),
        }

    def memory(self) -> dict:
        d = self.command(CMD["MEMORY"])
        total, used, free, files = struct.unpack_from("<IIII", d, 0)
        return {"total": total, "used": used, "free": free, "files": files}

    def state(self) -> dict:
        d = self.command(CMD["GET_STATE"])
        return {
            "locked": bool(d[0]),
            "pin_set": bool(d[1]),
            "retries_left": d[2],
            "slot_types": list(d[3:7]),
            "oath_count": d[7],
            "touching": bool(d[8]),
        }

    def config(self) -> dict:
        d = self.command(CMD["GET_CONFIG"])
        return {
            "brightness": d[4],
            "flags": d[5],
            "presence_timeout": d[6],
            "name": d[8:8 + NAME_MAX].split(b"\x00")[0].decode(),
        }

    def set_config(self, *, brightness=None, flags=None, presence_timeout=None, name=None):
        mask = 0
        b, f, t = 6, 0, 15
        n = b""
        if brightness is not None:
            mask |= 0x01
            b = max(0, min(15, brightness))
        if flags is not None:
            mask |= 0x02
            f = flags
        if presence_timeout is not None:
            mask |= 0x04
            t = max(1, min(60, presence_timeout))
        if name is not None:
            mask |= 0x08
            n = name.encode()[:NAME_MAX - 1]
        payload = build_config_payload(mask=mask, brightness=b, flags=f,
                                       presence_timeout=t, name=n)
        return self.command(CMD["SET_CONFIG"], payload)

    def pin_set(self, pin: str):
        return self.command(CMD["PIN_SET"], pin.encode() + b"\x00")

    def pin_change(self, old: str, new: str):
        payload = old.encode() + b"\x00" + new.encode() + b"\x00"
        return self.command(CMD["PIN_CHANGE"], payload)

    def pin_verify(self, pin: str):
        return self.command(CMD["PIN_VERIFY"], pin.encode() + b"\x00")

    def slot_get(self, index: int) -> dict:
        d = self.command(CMD["SLOT_GET"], bytes([index]))
        stype, touch = d[1], d[2]
        counter = struct.unpack_from("<I", d, 4)[0]
        return {"index": index, "type": stype, "require_touch": bool(touch), "counter": counter}

    def slot_set(self, index, stype, secret, require_touch=False, counter=0):
        payload = build_slot_payload(index, stype, secret, require_touch, counter)
        return self.command(CMD["SLOT_SET"], payload)

    def slot_clear(self, index: int):
        return self.command(CMD["SLOT_CLEAR"], bytes([index]))

    def slot_type(self, index: int):
        return self.command(CMD["SLOT_TYPE"], bytes([index]))

    def chalresp(self, index: int, challenge: bytes, touch=False) -> bytes:
        payload = bytes([index, 1 if touch else 0, 0, 0]) + challenge
        return self.command(CMD["CHALRESP"], payload)

    def oath_list(self):
        d = self.command(CMD["OATH_LIST"])
        count = d[0]
        out = []
        for i in range(count):
            off = 1 + i * (LABEL_MAX + 3)
            label = d[off:off + LABEL_MAX].split(b"\x00")[0].decode()
            kind, digits, period = d[off + LABEL_MAX], d[off + LABEL_MAX + 1], d[off + LABEL_MAX + 2]
            out.append({"index": i, "label": label, "kind": kind, "digits": digits,
                        "period": period})
        return out

    def oath_add(self, label, kind, algo, digits, period, counter, secret):
        payload = build_oath_payload(label, kind, algo, digits, period, counter, secret)
        return self.command(CMD["OATH_ADD"], payload)

    def oath_del(self, label: str):
        return self.command(CMD["OATH_DEL"], label.encode() + b"\x00")

    def oath_code(self, label: str):
        d = self.command(CMD["OATH_CODE"], label.encode() + b"\x00")
        return {"kind": d[0], "code": d[1:9].split(b"\x00")[0].decode()}

    def set_time(self, unix_seconds: int):
        return self.command(CMD["SET_TIME"], struct.pack("<Q", unix_seconds))


# -------------------------------------------------------------------- CLI --
def require_unlocked(kf: KeyFob):
    st = kf.state()
    if st["pin_set"] and st["locked"]:
        raise SystemExit("device is locked: verify the PIN first (unlock command)")


def main():
    ap = argparse.ArgumentParser(description="KeyFob host CLI (KFP v1)")
    sub = ap.add_subparsers(dest="cmd", required=True)

    sub.add_parser("info", help="show device identity and memory")
    sub.add_parser("state", help="show lock/slot state")
    sub.add_parser("ping", help="protocol check")
    sub.add_parser("sync-time", help="set device clock from host")

    p = sub.add_parser("unlock", help="verify PIN")
    p.add_argument("pin")
    p = sub.add_parser("set-pin", help="set initial PIN")
    p.add_argument("pin")
    p = sub.add_parser("change-pin")
    p.add_argument("old")
    p.add_argument("new")
    sub.add_parser("lock", help="re-lock")

    p = sub.add_parser("config", help="read config")
    p = sub.add_parser("set-config")
    p.add_argument("--brightness", type=int)
    p.add_argument("--timeout", type=int, help="presence timeout seconds")
    p.add_argument("--name")
    p.add_argument("--steady", action="store_true", help="LED steady (no blink)")
    p.add_argument("--no-steady", action="store_true", help="LED blinks when idle")
    p.add_argument("--keyboard", action="store_true", help="enable typing interface")
    p.add_argument("--no-keyboard", action="store_true", help="disable typing interface")
    p.add_argument("--touch-typing", action="store_true", help="typing requires touch")
    p.add_argument("--no-touch-typing", action="store_true", help="typing does not require touch")

    p = sub.add_parser("slot", help="show slot")
    p.add_argument("index", type=int, choices=range(0, 4))
    p = sub.add_parser("slot-set")
    p.add_argument("index", type=int, choices=range(0, 4))
    p.add_argument("type", choices=["password", "hotp", "chalresp"])
    p.add_argument("secret", help="hex/base32 (hotp/chalresp) or text (password)")
    p.add_argument("--touch", action="store_true")
    p.add_argument("--counter", type=int, default=0)
    p = sub.add_parser("slot-clear")
    p.add_argument("index", type=int, choices=range(0, 4))
    p = sub.add_parser("slot-type")
    p.add_argument("index", type=int, choices=range(0, 4))

    p = sub.add_parser("chalresp", help="host-driven challenge-response with local verification")
    p.add_argument("index", type=int, choices=range(0, 4))
    p.add_argument("challenge_hex")
    p.add_argument("key_hex", help="host copy of the slot key, used to verify")
    p.add_argument("--touch", action="store_true")

    sub.add_parser("oath-list")
    p = sub.add_parser("oath-add")
    p.add_argument("label")
    p.add_argument("secret")
    p.add_argument("--hotp", action="store_true")
    p.add_argument("--sha256", action="store_true")
    p.add_argument("--digits", type=int, default=6)
    p.add_argument("--period", type=int, default=30)
    p.add_argument("--counter", type=int, default=0)
    p = sub.add_parser("oath-del")
    p.add_argument("label")
    p = sub.add_parser("oath-code")
    p.add_argument("label")

    sub.add_parser("bootsel", help="reboot device to BOOTSEL")
    sub.add_parser("factory-reset", help="erase all secrets (needs touch)")

    args = ap.parse_args()
    kf = KeyFob()

    if args.cmd == "info":
        print(json.dumps({"info": kf.info(), "memory": kf.memory()}, indent=2))
    elif args.cmd == "state":
        print(json.dumps(kf.state(), indent=2))
    elif args.cmd == "ping":
        t0 = time.time()
        kf.command(CMD["PING"], b"hello")
        print(f"ping ok ({(time.time() - t0) * 1000:.1f} ms)")
    elif args.cmd == "sync-time":
        kf.set_time(int(time.time()))
        print("device time synced")
    elif args.cmd == "unlock":
        kf.pin_verify(args.pin)
        print("unlocked")
    elif args.cmd == "set-pin":
        kf.pin_set(args.pin)
        print("PIN set")
    elif args.cmd == "change-pin":
        kf.pin_change(args.old, args.new)
        print("PIN changed")
    elif args.cmd == "lock":
        kf.command(CMD["LOCK"])
        print("locked")
    elif args.cmd == "config":
        print(json.dumps(kf.config(), indent=2))
    elif args.cmd == "set-config":
        require_unlocked(kf)
        # Flags are read-modify-write: only the bits the user named are
        # changed, so unrelated settings survive (previously every set-config
        # call reset flags to "keyboard on", wiping e.g. touch requirements).
        flags = None
        if args.steady or args.no_steady or args.keyboard or args.no_keyboard \
                or args.touch_typing or args.no_touch_typing:
            flags = kf.config()["flags"]
            if args.steady:        flags = (flags | 0x01) & 0xFF
            if args.no_steady:     flags = (flags & ~0x01) & 0xFF
            if args.keyboard:      flags = (flags | 0x04) & 0xFF
            if args.no_keyboard:   flags = (flags & ~0x04) & 0xFF
            if args.touch_typing:  flags = (flags | 0x02) & 0xFF
            if args.no_touch_typing: flags = (flags & ~0x02) & 0xFF
        kf.set_config(brightness=args.brightness, flags=flags,
                      presence_timeout=args.timeout, name=args.name)
        print("configuration applied")
    elif args.cmd == "slot":
        print(json.dumps(kf.slot_get(args.index), indent=2))
    elif args.cmd == "slot-set":
        require_unlocked(kf)
        types = {"password": 1, "hotp": 2, "chalresp": 3}
        if args.type == "password":
            secret = args.secret.encode()
        else:
            secret = parse_secret(args.secret)
        kf.slot_set(args.index, types[args.type], secret, args.touch, args.counter)
        print(f"slot {args.index} saved ({args.type}); secret is not readable afterwards")
    elif args.cmd == "slot-clear":
        require_unlocked(kf)
        kf.slot_clear(args.index)
        print(f"slot {args.index} cleared")
    elif args.cmd == "slot-type":
        kf.slot_type(args.index)
        print(f"slot {args.index} typed (check the focused text field)")
    elif args.cmd == "chalresp":
        challenge = bytes.fromhex(args.challenge_hex)
        key = bytes.fromhex(args.key_hex)
        got = kf.chalresp(args.index, challenge, args.touch)
        want = hmac.new(key, challenge, hashlib.sha256).digest()
        if hmac.compare_digest(got, want):
            print("VERIFIED: response matches expected HMAC-SHA256")
            print("response:", got.hex())
        else:
            print("FAILED: response does not match")
            print("got: ", got.hex())
            print("want:", want.hex())
            sys.exit(1)
    elif args.cmd == "oath-list":
        for acc in kf.oath_list():
            kind = "TOTP" if acc["kind"] == 0 else "HOTP"
            print(f"[{acc['index']}] {acc['label']:<32} {kind} {acc['digits']} digits period {acc['period']}s")
    elif args.cmd == "oath-add":
        require_unlocked(kf)
        kf.oath_add(args.label, 1 if args.hotp else 0, 1 if args.sha256 else 0,
                    args.digits, args.period, args.counter, parse_secret(args.secret))
        print(f"account added: {args.label}")
    elif args.cmd == "oath-del":
        require_unlocked(kf)
        kf.oath_del(args.label)
        print(f"account deleted: {args.label}")
    elif args.cmd == "oath-code":
        r = kf.oath_code(args.label)
        print(f"{args.label}: {r['code']} ({'HOTP' if r['kind'] else 'TOTP'})")
    elif args.cmd == "bootsel":
        kf.command(CMD["REBOOT_BOOTSEL"])
        print("device rebooting to BOOTSEL")
    elif args.cmd == "factory-reset":
        print("touch the presence contact (bridge GP8 to GND) within 30 s...")
        kf.command(CMD["FACTORY_RESET"], b"\x5a", timeout_ms=45000)
        print("factory reset complete")


if __name__ == "__main__":
    main()
