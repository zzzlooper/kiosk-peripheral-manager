#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
RUNTIME_ROOT="${KIOSK_RUNTIME_ROOT:-/tmp/kiosk}"
DAEMON_PID_FILE="$RUNTIME_ROOT/run/kiosk-peripheral-manager.pid"

python3 "$ROOT_DIR/mocks/device_hub.py" --runtime-root "$RUNTIME_ROOT" stop all >/dev/null || true

if [[ -f "$DAEMON_PID_FILE" ]]; then
  if kill -0 "$(cat "$DAEMON_PID_FILE")" 2>/dev/null; then
    kill -TERM "$(cat "$DAEMON_PID_FILE")"
    wait "$(cat "$DAEMON_PID_FILE")" 2>/dev/null || true
  fi
  rm -f "$DAEMON_PID_FILE"
fi

printf 'demo stopped\n'
