#!/usr/bin/env bash
set -euo pipefail

RUNTIME_ROOT="${KIOSK_RUNTIME_ROOT:-/tmp/kiosk}"
LOG_FILE="$RUNTIME_ROOT/logs/kiosk.log"

if [[ ! -f "$LOG_FILE" ]]; then
  echo "log file not found: $LOG_FILE" >&2
  exit 1
fi

tail -n "${1:-100}" "$LOG_FILE"
