#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
RUNTIME_ROOT="${KIOSK_RUNTIME_ROOT:-/tmp/kiosk}"
DEVICE="${1:-scanner}"
FRAME="${2:-BROKEN\n}"

python3 "$ROOT_DIR/mocks/device_hub.py" --runtime-root "$RUNTIME_ROOT" control "$DEVICE" "RAW $FRAME"
