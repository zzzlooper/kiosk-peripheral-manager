#!/usr/bin/env bash
set -euo pipefail

RUNTIME_ROOT="${KIOSK_RUNTIME_ROOT:-/tmp/kiosk}"

mkdir -p "$RUNTIME_ROOT/dev" \
         "$RUNTIME_ROOT/logs" \
         "$RUNTIME_ROOT/run/control" \
         "$RUNTIME_ROOT/run/pids"

printf 'runtime prepared at %s\n' "$RUNTIME_ROOT"
