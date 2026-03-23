#!/usr/bin/env python3
from __future__ import annotations

import argparse
import json
import signal
import subprocess
import sys
import time
from pathlib import Path

import device_hub
from common import ensure_runtime_dirs

REPO_ROOT = Path(__file__).resolve().parents[1]
DEFAULT_CONFIG = REPO_ROOT / "config" / "kiosk.conf"


def render_runtime_config(template_path: Path, runtime_root: Path) -> Path:
    ensure_runtime_dirs(runtime_root)
    rendered_path = runtime_root / "run" / "scenario.kiosk.conf"
    rendered_lines: list[str] = []

    for line in template_path.read_text(encoding="utf-8").splitlines():
        if line.startswith("log_path="):
            rendered_lines.append(f"log_path={runtime_root / 'logs' / 'kiosk.log'}")
        elif line.startswith("device_dir="):
            rendered_lines.append(f"device_dir={runtime_root / 'dev'}")
        else:
            rendered_lines.append(line)

    rendered_path.write_text("\n".join(rendered_lines) + "\n", encoding="utf-8")
    return rendered_path


def wait_for_log(
    log_path: Path,
    *,
    component: str | None = None,
    event: str | None = None,
    timeout: float = 10.0,
) -> dict:
    deadline = time.monotonic() + timeout
    seen = set()
    while time.monotonic() < deadline:
        if log_path.exists():
            for line in log_path.read_text(encoding="utf-8").splitlines():
                if line in seen:
                    continue
                seen.add(line)
                record = json.loads(line)
                if component is not None and record.get("component") != component:
                    continue
                if event is not None and record.get("event") != event:
                    continue
                return record
        time.sleep(0.1)
    raise TimeoutError(
        f"timeout waiting for log component={component!r} event={event!r}"
    )


def run_demo(runtime_root: Path, config: Path) -> None:
    effective_config = render_runtime_config(config, runtime_root)
    log_path = runtime_root / "logs" / "kiosk.log"
    daemon_log = runtime_root / "logs" / "daemon.stdout.log"
    daemon_stdout = daemon_log.open("ab")
    daemon = subprocess.Popen(
        [
            str(REPO_ROOT / "bin" / "kiosk-peripheral-manager"),
            "-c",
            str(effective_config),
        ],
        cwd=str(REPO_ROOT),
        stdout=daemon_stdout,
        stderr=subprocess.STDOUT,
        start_new_session=True,
    )

    try:
        device_hub.start_device(runtime_root, "scanner", None, None, None, 0.0)
        device_hub.start_device(runtime_root, "printer", None, "ack", 0.0, None)
        wait_for_log(log_path, component="scanner", event="connected")
        wait_for_log(log_path, component="printer", event="connected")

        device_hub.send_control(runtime_root, "scanner", "SEND QR-12345")
        wait_for_log(log_path, component="scanner", event="scan_received")

        device_hub.start_device(runtime_root, "card", None, "ok", 0.0, None)
        wait_for_log(log_path, component="card_reader", event="connected")

        device_hub.send_control(runtime_root, "printer", "DELAY 3.0")
        device_hub.send_control(runtime_root, "scanner", "SEND PAY:2500:TXN-DEMO-1")
        print(wait_for_log(log_path, component="dispatcher", event="print_job_queued"))
        time.sleep(0.5)
        device_hub.stop_device(runtime_root, "printer", None)
        wait_for_log(log_path, component="hotplug", event="device_removed")

        device_hub.start_device(runtime_root, "printer", None, "ack", 0.0, None)
        wait_for_log(log_path, component="printer", event="job_acknowledged")

        device_hub.send_control(runtime_root, "scanner", "RAW BROKEN\n")
        wait_for_log(log_path, component="scanner", event="parse_error")
    finally:
        for device in ("scanner", "card", "printer"):
            try:
                device_hub.stop_device(runtime_root, device, None)
            except Exception:
                pass
        daemon.send_signal(signal.SIGTERM)
        daemon.wait(timeout=10)
        daemon_stdout.close()


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("scenario", choices=["demo"])
    parser.add_argument("--runtime-root", default="/tmp/kiosk")
    parser.add_argument("--config", default=str(DEFAULT_CONFIG))
    args = parser.parse_args()

    runtime_root = Path(args.runtime_root)
    config = Path(args.config)

    if args.scenario == "demo":
        run_demo(runtime_root, config)
        return 0
    return 1


if __name__ == "__main__":
    sys.exit(main())
