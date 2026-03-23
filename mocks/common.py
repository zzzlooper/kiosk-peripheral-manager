from __future__ import annotations

import os
import shutil
import signal
import time
from pathlib import Path

DEFAULT_NAMES = {
    "scanner": "scanner0",
    "card": "card0",
    "printer": "printer0",
}


def ensure_runtime_dirs(runtime_root: Path) -> None:
    for relative in ("dev", "logs", "run", "run/control", "run/pids"):
        (runtime_root / relative).mkdir(parents=True, exist_ok=True)


def cleanup_path(path: Path) -> None:
    try:
        if path.is_dir() and not path.is_symlink():
            shutil.rmtree(path)
        elif path.exists() or path.is_symlink():
            path.unlink()
    except FileNotFoundError:
        pass


def control_socket_path(runtime_root: Path, name: str) -> Path:
    return runtime_root / "run" / "control" / f"{name}.ctl"


def pid_path(runtime_root: Path, device: str) -> Path:
    return runtime_root / "run" / "pids" / f"{device}.pid"


def log_path(runtime_root: Path, device: str) -> Path:
    return runtime_root / "logs" / f"{device}.mock.log"


def device_path(runtime_root: Path, name: str) -> Path:
    return runtime_root / "dev" / name


def create_fifo(path: Path) -> None:
    cleanup_path(path)
    os.mkfifo(path)


def open_control_fifo(path: Path) -> int:
    create_fifo(path)
    return os.open(path, os.O_RDWR | os.O_NONBLOCK)


def decode_escapes(value: str) -> str:
    return value.replace("\\n", "\n").replace("\\r", "\r").replace("\\t", "\t")


def process_alive(pid: int) -> bool:
    try:
        os.kill(pid, 0)
    except ProcessLookupError:
        return False
    except PermissionError:
        return True
    return True


def wait_for(predicate, timeout: float = 5.0, interval: float = 0.05) -> bool:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if predicate():
            return True
        time.sleep(interval)
    return predicate()


def terminate_pid(pid: int, timeout: float = 3.0) -> None:
    try:
        os.kill(pid, signal.SIGTERM)
    except ProcessLookupError:
        return
    if wait_for(lambda: not process_alive(pid), timeout=timeout):
        return
    os.kill(pid, signal.SIGKILL)
    wait_for(lambda: not process_alive(pid), timeout=1.0)
