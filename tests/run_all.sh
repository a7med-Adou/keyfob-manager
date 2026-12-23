#!/usr/bin/env bash
# Run the full host-side verification suite for KeyFob:
#   1. crypto + OTP RFC-vector tests (tests/host_test/main.c)
#   2. flash persistence tests (tests/host_test/store_test.c)
#   3. firmware compile check against stub SDK headers (tests/check_firmware.sh)
#   4. web app + desktop JS syntax (node --check)
#   5. CLI syntax + Python unit tests (tests/test_keyfobctl.py)
#
# Usage: tests/run_all.sh [compiler]   (default: gcc; e.g. "zig cc" also works)
set -e
CC="${1:-gcc}"
NODE="${NODE:-node}"
PYTHON="${PYTHON:-python3}"
DIR="$(cd "$(dirname "$0")/.." && pwd)"
cd "$DIR"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

echo "=== 1/5 host crypto/OTP tests ==="
$CC -std=c11 -Wall -Wextra -I firmware/src -I common \
    tests/host_test/main.c firmware/src/otp.c firmware/src/crypto/sha1.c \
    firmware/src/crypto/sha256.c firmware/src/crypto/hmac.c -o "$TMP/host_test"
"$TMP/host_test"

echo "=== 2/5 store persistence tests ==="
$CC -std=c11 -Wall -Wextra -DKF_HOST_TEST -I tests/pico_stub -I firmware/src -I common \
    tests/host_test/store_test.c firmware/src/store.c -o "$TMP/store_test"
"$TMP/store_test"

echo "=== 3/5 firmware compile check (stub SDK headers) ==="
bash tests/check_firmware.sh "$CC"

echo "=== 4/5 JS syntax ==="
"$NODE" --check webapp/app.js
"$NODE" --check desktop/main.js
"$NODE" --check desktop/preload.js
echo "JS syntax OK"

echo "=== 5/5 CLI syntax + Python unit tests ==="
"$PYTHON" -m py_compile host/keyfobctl.py
"$PYTHON" -m unittest discover -s tests -p "test_*.py"

echo
echo "ALL CHECKS PASSED"
