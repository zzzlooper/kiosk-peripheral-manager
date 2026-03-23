#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
RUNTIME_ROOT="${KIOSK_RUNTIME_ROOT:-/tmp/kiosk}"
CONFIG_TEMPLATE="${1:-$ROOT_DIR/config/kiosk.conf}"
DAEMON_PID_FILE="$RUNTIME_ROOT/run/kiosk-peripheral-manager.pid"
EFFECTIVE_CONFIG="$RUNTIME_ROOT/run/kiosk.generated.conf"

"$ROOT_DIR/scripts/setup_runtime.sh"
make -C "$ROOT_DIR"

sed \
  -e "s|^log_path=.*|log_path=$RUNTIME_ROOT/logs/kiosk.log|" \
  -e "s|^device_dir=.*|device_dir=$RUNTIME_ROOT/dev|" \
  "$CONFIG_TEMPLATE" >"$EFFECTIVE_CONFIG"

if [[ -f "$DAEMON_PID_FILE" ]] && kill -0 "$(cat "$DAEMON_PID_FILE")" 2>/dev/null; then
  echo "daemon already running"
  exit 1
fi

"$ROOT_DIR/bin/kiosk-peripheral-manager" -c "$EFFECTIVE_CONFIG" \
  >"$RUNTIME_ROOT/logs/daemon.stdout.log" 2>&1 &
echo $! >"$DAEMON_PID_FILE"

python3 "$ROOT_DIR/mocks/device_hub.py" --runtime-root "$RUNTIME_ROOT" start scanner --interval 0
python3 "$ROOT_DIR/mocks/device_hub.py" --runtime-root "$RUNTIME_ROOT" start printer --mode ack --delay 0

printf 'daemon pid: %s\n' "$(cat "$DAEMON_PID_FILE")"
printf 'runtime root: %s\n' "$RUNTIME_ROOT"
printf 'config path: %s\n' "$EFFECTIVE_CONFIG"
printf 'start card later with: python3 %s/mocks/device_hub.py --runtime-root %s start card --mode ok --delay 0\n' "$ROOT_DIR" "$RUNTIME_ROOT"
