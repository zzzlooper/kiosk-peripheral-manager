#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
RUNTIME_ROOT="${KIOSK_RUNTIME_ROOT:-/tmp/kiosk}"
DEVICE="${1:?usage: inject_disconnect.sh <scanner|card|printer>}"

python3 "$ROOT_DIR/mocks/device_hub.py" --runtime-root "$RUNTIME_ROOT" stop "$DEVICE"
