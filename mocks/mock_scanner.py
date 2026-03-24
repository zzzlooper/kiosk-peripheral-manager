#!/usr/bin/env python3
from __future__ import annotations

import argparse
import os
import select
import signal
import sys
import time
from pathlib import Path

from common import (
    cleanup_path,
    control_socket_path,
    create_fifo,
    decode_escapes,
    device_path,
    ensure_runtime_dirs,
    open_control_fifo,
)


class ScannerMock:
    def __init__(self, runtime_root: Path, name: str, interval: float) -> None:
        self.runtime_root = runtime_root
        self.name = name
        self.interval = interval
        self.running = True
        self.counter = 1
        self.control_buffer = ""
        self.control_fd: int | None = None
        self.device_fd: int | None = None
        self.device_dir = device_path(runtime_root, name)
        self.output_fifo = self.device_dir / "out"
        self.control_path = control_socket_path(runtime_root, name)

    def setup(self) -> None:
        ensure_runtime_dirs(self.runtime_root)
        cleanup_path(self.device_dir)
        self.device_dir.mkdir(parents=True, exist_ok=True)
        create_fifo(self.output_fifo)
        self.device_fd = os.open(self.output_fifo, os.O_RDWR | os.O_NONBLOCK)
        self.control_fd = open_control_fifo(self.control_path)

    def cleanup(self) -> None:
        if self.device_fd is not None:
            os.close(self.device_fd)
        if self.control_fd is not None:
            os.close(self.control_fd)
        cleanup_path(self.device_dir)
        cleanup_path(self.control_path)

    def send_frame(self, frame: str) -> None:
        if self.device_fd is not None:
            os.write(self.device_fd, frame.encode("utf-8"))

    def handle_command(self, command: str) -> None:
        if command.startswith("SEND "):
            self.send_frame(f"SCAN:{command[5:]}\n")
        elif command.startswith("RAW "):
            self.send_frame(decode_escapes(command[4:]))
        elif command == "EXIT":
            self.running = False

    def pump_control(self) -> None:
        control_fd = self.control_fd
        if control_fd is None:
            raise RuntimeError(
                "scanner mock control loop started before setup completed"
            )

        chunk = os.read(control_fd, 4096).decode("utf-8", errors="replace")
        if not chunk:
            return
        self.control_buffer += chunk
        while "\n" in self.control_buffer:
            line, self.control_buffer = self.control_buffer.split("\n", 1)
            line = line.rstrip("\r")
            if line:
                self.handle_command(line)

    def loop(self) -> None:
        next_emit = time.monotonic() + self.interval if self.interval > 0 else None
        while self.running:
            control_fd = self.control_fd
            if control_fd is None:
                raise RuntimeError("scanner mock loop started before setup completed")

            timeout = 0.2
            if next_emit is not None:
                timeout = max(0.0, min(timeout, next_emit - time.monotonic()))
            ready, _, _ = select.select([control_fd], [], [], timeout)
            if ready:
                self.pump_control()
            if next_emit is not None and time.monotonic() >= next_emit:
                self.send_frame(f"SCAN:QR-AUTO-{self.counter:04d}\n")
                self.counter += 1
                next_emit = time.monotonic() + self.interval


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--runtime-root", default="/tmp/kiosk")
    parser.add_argument("--name", default="scanner0")
    parser.add_argument("--interval", type=float, default=0.0)
    parser.add_argument("--transport", default="fifo")
    args = parser.parse_args()

    if args.transport != "fifo":
        raise SystemExit(
            "scanner mock currently supports fifo transport in this environment"
        )

    runtime_root = Path(args.runtime_root)
    mock = ScannerMock(runtime_root, args.name, args.interval)

    def handle_signal(signum, frame) -> None:
        del signum, frame
        mock.running = False

    signal.signal(signal.SIGTERM, handle_signal)
    signal.signal(signal.SIGINT, handle_signal)

    try:
        mock.setup()
        print(mock.device_dir, flush=True)
        mock.loop()
    finally:
        mock.cleanup()

    return 0


if __name__ == "__main__":
    sys.exit(main())
