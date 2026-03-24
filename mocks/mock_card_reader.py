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


class CardReaderMock:
    def __init__(self, runtime_root: Path, name: str, mode: str, delay: float) -> None:
        self.runtime_root = runtime_root
        self.name = name
        self.mode = mode
        self.delay = delay
        self.running = True
        self.control_buffer = ""
        self.request_buffer = ""
        self.pending: list[tuple[float, str]] = []
        self.control_fd: int | None = None
        self.request_fd: int | None = None
        self.response_fd: int | None = None
        self.device_dir = device_path(runtime_root, name)
        self.input_fifo = self.device_dir / "in"
        self.output_fifo = self.device_dir / "out"
        self.control_path = control_socket_path(runtime_root, name)

    def setup(self) -> None:
        ensure_runtime_dirs(self.runtime_root)
        cleanup_path(self.device_dir)
        self.device_dir.mkdir(parents=True, exist_ok=True)
        create_fifo(self.input_fifo)
        create_fifo(self.output_fifo)
        self.request_fd = os.open(self.input_fifo, os.O_RDWR | os.O_NONBLOCK)
        self.response_fd = os.open(self.output_fifo, os.O_RDWR | os.O_NONBLOCK)
        self.control_fd = open_control_fifo(self.control_path)

    def cleanup(self) -> None:
        for fd in (self.request_fd, self.response_fd, self.control_fd):
            if fd is not None:
                os.close(fd)
        cleanup_path(self.device_dir)
        cleanup_path(self.control_path)

    def handle_command(self, command: str) -> None:
        if command.startswith("MODE "):
            self.mode = command.split(" ", 1)[1]
        elif command.startswith("DELAY "):
            self.delay = float(command.split(" ", 1)[1])
        elif command.startswith("RAW "):
            self.write_response(decode_escapes(command[4:]))
        elif command == "EXIT":
            self.running = False

    def write_response(self, frame: str) -> None:
        if self.response_fd is not None:
            os.write(self.response_fd, frame.encode("utf-8"))

    def schedule_response(self, frame: str) -> None:
        self.pending.append((time.monotonic() + self.delay, frame))

    def handle_request(self, line: str) -> None:
        parts = line.split(":")
        if len(parts) != 4 or parts[0] != "REQ" or parts[1] != "AUTH":
            self.schedule_response("BROKEN\n")
            return

        txn_id = parts[3]
        if self.mode == "ok":
            self.schedule_response(f"RESP:OK:{txn_id}:APPROVED\n")
        elif self.mode == "error":
            self.schedule_response(f"RESP:ERR:{txn_id}:DECLINED\n")
        elif self.mode == "badframe":
            self.schedule_response(f"BROKEN:{txn_id}\n")
        elif self.mode == "timeout":
            return
        else:
            self.schedule_response(f"RESP:ERR:{txn_id}:UNSUPPORTED_MODE\n")

    def pump_fd(self, fd: int, buffer_name: str, handler) -> None:
        chunk = os.read(fd, 4096).decode("utf-8", errors="replace")
        if not chunk:
            return
        buffer = getattr(self, buffer_name) + chunk
        while "\n" in buffer:
            line, buffer = buffer.split("\n", 1)
            line = line.rstrip("\r")
            if line:
                handler(line)
        setattr(self, buffer_name, buffer)

    def flush_pending(self) -> None:
        now = time.monotonic()
        ready = [item for item in self.pending if item[0] <= now]
        self.pending = [item for item in self.pending if item[0] > now]
        for _, frame in ready:
            self.write_response(frame)

    def loop(self) -> None:
        while self.running:
            control_fd = self.control_fd
            request_fd = self.request_fd
            if control_fd is None or request_fd is None:
                raise RuntimeError(
                    "card reader mock loop started before setup completed"
                )

            timeout = 0.2
            if self.pending:
                timeout = max(0.0, min(timeout, self.pending[0][0] - time.monotonic()))
            ready, _, _ = select.select([control_fd, request_fd], [], [], timeout)
            for fd in ready:
                if fd == control_fd:
                    self.pump_fd(control_fd, "control_buffer", self.handle_command)
                elif fd == request_fd:
                    self.pump_fd(request_fd, "request_buffer", self.handle_request)
            self.flush_pending()


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--runtime-root", default="/tmp/kiosk")
    parser.add_argument("--name", default="card0")
    parser.add_argument(
        "--mode", default="ok", choices=["ok", "error", "timeout", "badframe"]
    )
    parser.add_argument("--delay", type=float, default=0.0)
    parser.add_argument("--transport", default="fifo")
    args = parser.parse_args()

    if args.transport != "fifo":
        raise SystemExit(
            "card reader mock currently supports fifo transport in this environment"
        )

    runtime_root = Path(args.runtime_root)
    mock = CardReaderMock(runtime_root, args.name, args.mode, args.delay)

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
