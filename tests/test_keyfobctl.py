#!/usr/bin/env python3
"""Unit tests for host/keyfobctl.py: payload builders, secret parsing, and
cross-checks of the protocol constants against the canonical C header.

No HID device is needed. Run with:
    python3 -m unittest discover -s tests -p "test_*.py"
(or just: tests/run_all.sh)
"""
import os
import re
import struct
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "host"))
import keyfobctl as kf  # noqa: E402

REPO_ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")


class TestParseSecret(unittest.TestCase):
    def test_hex_lowercase(self):
        self.assertEqual(kf.parse_secret("0011aabb"), bytes.fromhex("0011aabb"))

    def test_hex_uppercase(self):
        self.assertEqual(kf.parse_secret("AABB"), b"\xaa\xbb")

    def test_base32_rfc4648_vector(self):
        # base32("foo") == "MZXW6==="; unpadded input must be accepted.
        self.assertEqual(kf.parse_secret("MZXW6"), b"foo")

    def test_base32_classic_secret(self):
        # Well-known example secret; decodes to 10 bytes.
        self.assertEqual(len(kf.parse_secret("JBSWY3DPEHPK3PXP")), 10)

    def test_hex_looking_base32_is_treated_as_hex(self):
        # Documented ambiguity: an even-length all-hex string is hex.
        self.assertEqual(kf.parse_secret("ABCD"), b"\xab\xcd")


class TestConfigPayload(unittest.TestCase):
    def test_size_and_layout(self):
        p = kf.build_config_payload(mask=0x0F, brightness=8, flags=0x05,
                                    presence_timeout=15, name=b"MyKey")
        self.assertEqual(len(p), kf.CONFIG_SIZE)
        self.assertEqual(len(p), 40)
        mask, bright, flags, timeout, rfu = struct.unpack_from("<IBBBB", p, 0)
        self.assertEqual((mask, bright, flags, timeout, rfu), (0x0F, 8, 0x05, 15, 0))
        self.assertEqual(p[8:13], b"MyKey")
        self.assertEqual(p[13:], b"\x00" * (32 - 5))  # NUL-padded name field

    def test_name_longer_than_field_rejected_by_caller(self):
        # The KeyFob.set_config method truncates to NAME_MAX-1; the builder
        # itself requires the caller to respect the bound.
        with self.assertRaises(AssertionError):
            kf.build_config_payload(mask=0x08, name=b"x" * 33)


class TestSlotPayload(unittest.TestCase):
    def test_size_and_layout(self):
        secret = bytes(range(16))
        p = kf.build_slot_payload(2, 2, secret, require_touch=True, counter=7)
        self.assertEqual(len(p), kf.SLOT_SIZE)
        self.assertEqual(len(p), 73)
        self.assertEqual(p[0], 2)                       # index
        self.assertEqual(p[1], 2)                       # type = HOTP
        self.assertEqual(p[2], 1)                       # require_touch
        self.assertEqual(p[3], 0)                       # rfu
        self.assertEqual(struct.unpack_from("<I", p, 4)[0], 7)  # counter
        self.assertEqual(p[8], 16)                      # secret_len
        self.assertEqual(p[9:25], secret)
        self.assertEqual(p[25:], b"\x00" * (64 - 16))   # zero padding

    def test_empty_secret(self):
        p = kf.build_slot_payload(0, 0, b"")
        self.assertEqual(len(p), 73)
        self.assertEqual(p[8], 0)

    def test_secret_too_long(self):
        with self.assertRaises(ValueError):
            kf.build_slot_payload(0, 1, b"x" * 65)


class TestOathPayload(unittest.TestCase):
    def test_size_and_layout(self):
        secret = b"\x11" * 20
        p = kf.build_oath_payload("GitHub", 0, 1, 6, 30, 123, secret)
        self.assertEqual(len(p), kf.OATH_SIZE)
        self.assertEqual(len(p), 109)
        self.assertEqual(p[0:6], b"GitHub")
        self.assertEqual(p[31], 0)                      # NUL-terminated label
        self.assertEqual((p[32], p[33], p[34], p[35]), (0, 1, 6, 30))
        self.assertEqual(struct.unpack_from("<Q", p, 36)[0], 123)  # counter
        self.assertEqual(p[44], 20)                     # secret_len
        self.assertEqual(p[45:65], secret)
        self.assertEqual(p[65:], b"\x00" * (64 - 20))

    def test_label_truncated_and_terminated(self):
        p = kf.build_oath_payload("x" * 40, 0, 0, 6, 30, 0, b"\x11" * 16)
        self.assertEqual(len(p), 109)
        self.assertEqual(p[31], 0)                      # always NUL within label[32]

    def test_secret_too_long(self):
        with self.assertRaises(ValueError):
            kf.build_oath_payload("a", 0, 0, 6, 30, 0, b"x" * 65)


class TestConstantsMatchCHeader(unittest.TestCase):
    """The CLI must stay in sync with common/keyfob_protocol.h (KFP v1)."""

    @classmethod
    def setUpClass(cls):
        with open(os.path.join(REPO_ROOT, "common", "keyfob_protocol.h"),
                  encoding="utf-8") as f:
            cls.header = f.read()

    def test_command_codes(self):
        found = dict(re.findall(r"KFP_CMD_(\w+)\s*=\s*(0x[0-9A-Fa-f]+)", self.header))
        self.assertTrue(found, "no KFP_CMD_* entries found in header")
        expected = {name: int(code, 16) for name, code in found.items()}
        self.assertEqual(kf.CMD, expected)

    def test_status_codes(self):
        found = dict(re.findall(r"KFP_(OK|ERR_\w+)\s*=\s*(0x[0-9A-Fa-f]+)", self.header))
        self.assertTrue(found, "no KFP_OK/KFP_ERR_* entries found in header")
        expected = {int(code, 16) for code in found.values()}
        self.assertEqual(set(kf.STATUS), expected)

    def test_size_constants(self):
        # Must match the packed C struct sizes (also asserted in store_test.c).
        self.assertEqual(kf.CONFIG_SIZE, 40)
        self.assertEqual(kf.SLOT_SIZE, 73)
        self.assertEqual(kf.OATH_SIZE, 109)


if __name__ == "__main__":
    unittest.main()
