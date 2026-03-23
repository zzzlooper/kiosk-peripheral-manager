#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
RUNTIME_ROOT="${KIOSK_RUNTIME_ROOT:-/tmp/kiosk}"

python3 "$ROOT_DIR/mocks/device_hub.py" --runtime-root "$RUNTIME_ROOT" stop printer
