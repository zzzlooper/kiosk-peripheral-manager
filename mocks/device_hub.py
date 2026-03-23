#!/usr/bin/env python3
from __future__ import annotations

import argparse
import json
import os
import subprocess
import sys
from pathlib import Path

from common import (
    DEFAULT_NAMES,
    cleanup_path,
    control_socket_path,
    device_path,
    ensure_runtime_dirs,
    log_path,
    pid_path,
    process_alive,
    terminate_pid,
    wait_for,
)

SCRIPT_DIR = Path(__file__).resolve().parent
DEVICE_SCRIPTS = {
    "scanner": SCRIPT_DIR / "mock_scanner.py",
    "card": SCRIPT_DIR / "mock_card_reader.py",
    "printer": SCRIPT_DIR / "mock_printer.py",
}


def send_control(
    runtime_root: Path,
    device: str,
    command: str,
    name: str | None = None,
    timeout: float = 2.0,
) -> str:
    resolved_name = name or DEFAULT_NAMES[device]
    control_path = control_socket_path(runtime_root, resolved_name)

    def writer_ready() -> bool:
        return control_path.exists()

    if not wait_for(writer_ready, timeout=timeout):
        raise RuntimeError(f"control path not ready: {control_path}")

    encoded = command.replace("\n", "\\n").replace("\r", "\\r").replace("\t", "\\t")
    fd = os.open(control_path, os.O_WRONLY)
    try:
        os.write(fd, (encoded.rstrip("\n") + "\n").encode("utf-8"))
    finally:
        os.close(fd)
    return "sent"


def read_pid(runtime_root: Path, device: str) -> int | None:
    path = pid_path(runtime_root, device)
    if not path.exists():
        return None
    try:
        return int(path.read_text(encoding="utf-8").strip())
    except ValueError:
        return None


def wait_until_started(
    runtime_root: Path, device: str, name: str, timeout: float = 5.0
) -> bool:
    return wait_for(
        lambda: (
            control_socket_path(runtime_root, name).exists()
            and device_path(runtime_root, name).exists()
        ),
        timeout=timeout,
    )


def start_device(
    runtime_root: Path,
    device: str,
    name: str | None,
    mode: str | None,
    delay: float | None,
    interval: float | None,
    transport: str | None = None,
) -> dict:
    resolved_name = name or DEFAULT_NAMES[device]
    ensure_runtime_dirs(runtime_root)

    existing_pid = read_pid(runtime_root, device)
    if existing_pid and process_alive(existing_pid):
        raise SystemExit(f"{device} already running with pid {existing_pid}")

    command = [
        sys.executable,
        str(DEVICE_SCRIPTS[device]),
        "--runtime-root",
        str(runtime_root),
        "--name",
        resolved_name,
    ]
    if transport is None:
        transport = "fifo"
    if transport is not None:
        command.extend(["--transport", transport])
    if device == "scanner" and interval is not None:
        command.extend(["--interval", str(interval)])
    if device in {"card", "printer"} and mode is not None:
        command.extend(["--mode", mode])
    if device in {"card", "printer"} and delay is not None:
        command.extend(["--delay", str(delay)])

    output_path = log_path(runtime_root, device)
    with output_path.open("ab") as log_file:
        process = subprocess.Popen(
            command,
            stdout=log_file,
            stderr=log_file,
            cwd=str(SCRIPT_DIR),
            start_new_session=True,
        )

    pid_path(runtime_root, device).write_text(f"{process.pid}\n", encoding="utf-8")
    if not wait_until_started(runtime_root, device, resolved_name):
        raise SystemExit(f"timeout waiting for {device} to start")

    return {"device": device, "name": resolved_name, "pid": process.pid}


def stop_device(runtime_root: Path, device: str, name: str | None) -> list[dict]:
    if device == "all":
        results = []
        for entry in ("scanner", "card", "printer"):
            results.extend(stop_device(runtime_root, entry, None))
        return results

    resolved_name = name or DEFAULT_NAMES[device]
    pid = read_pid(runtime_root, device)
    try:
        send_control(runtime_root, device, "EXIT", name=resolved_name)
    except Exception:
        pass

    if pid:
        terminate_pid(pid)
    cleanup_path(pid_path(runtime_root, device))
    cleanup_path(control_socket_path(runtime_root, resolved_name))
    cleanup_path(device_path(runtime_root, resolved_name))
    return [{"device": device, "name": resolved_name, "pid": pid}]


def status_device(runtime_root: Path, device: str, name: str | None) -> list[dict]:
    if device == "all":
        return [
            item
            for entry in ("scanner", "card", "printer")
            for item in status_device(runtime_root, entry, None)
        ]

    resolved_name = name or DEFAULT_NAMES[device]
    pid = read_pid(runtime_root, device)
    return [
        {
            "device": device,
            "name": resolved_name,
            "pid": pid,
            "running": bool(pid and process_alive(pid)),
            "device_path": str(device_path(runtime_root, resolved_name)),
            "control_path": str(control_socket_path(runtime_root, resolved_name)),
        }
    ]


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--runtime-root", default="/tmp/kiosk")
    subparsers = parser.add_subparsers(dest="command", required=True)

    start_parser = subparsers.add_parser("start")
    start_parser.add_argument("device", choices=["scanner", "card", "printer"])
    start_parser.add_argument("--name")
    start_parser.add_argument("--mode")
    start_parser.add_argument("--delay", type=float)
    start_parser.add_argument("--interval", type=float)
    start_parser.add_argument("--transport", choices=["fifo", "pty", "unix_socket"])

    stop_parser = subparsers.add_parser("stop")
    stop_parser.add_argument("device", choices=["scanner", "card", "printer", "all"])
    stop_parser.add_argument("--name")

    control_parser = subparsers.add_parser("control")
    control_parser.add_argument("device", choices=["scanner", "card", "printer"])
    control_parser.add_argument("control_command")
    control_parser.add_argument("--name")

    status_parser = subparsers.add_parser("status")
    status_parser.add_argument(
        "device",
        choices=["scanner", "card", "printer", "all"],
        nargs="?",
        default="all",
    )
    status_parser.add_argument("--name")

    args = parser.parse_args()
    runtime_root = Path(args.runtime_root)

    if args.command == "start":
        result = start_device(
            runtime_root,
            args.device,
            args.name,
            args.mode,
            args.delay,
            args.interval,
            args.transport,
        )
        print(json.dumps(result))
        return 0

    if args.command == "stop":
        result = stop_device(runtime_root, args.device, args.name)
        print(json.dumps(result))
        return 0

    if args.command == "control":
        result = {
            "device": args.device,
            "reply": send_control(
                runtime_root, args.device, args.control_command, name=args.name
            ),
        }
        print(json.dumps(result))
        return 0

    result = status_device(runtime_root, args.device, args.name)
    print(json.dumps(result))
    return 0


if __name__ == "__main__":
    sys.exit(main())
