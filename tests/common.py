from __future__ import annotations

import json
import os
import shutil
import signal
import subprocess
import tempfile
import time
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[1]
BIN_PATH = REPO_ROOT / "bin" / "kiosk-peripheral-manager"
DEVICE_HUB = REPO_ROOT / "mocks" / "device_hub.py"


class IntegrationTestCase(unittest.TestCase):
    daemon: subprocess.Popen | None = None
    daemon_stdout = None

    @classmethod
    def setUpClass(cls) -> None:
        subprocess.check_call(["make"], cwd=REPO_ROOT)

    def setUp(self) -> None:
        self.runtime_root = Path(tempfile.mkdtemp(prefix="kiosk-tests-", dir="/tmp"))
        self.log_file = self.runtime_root / "logs" / "kiosk.log"
        self.config_path = self.runtime_root / "kiosk.conf"
        self.write_config()
        self.hub("stop", "all")

    def tearDown(self) -> None:
        self.stop_daemon()
        self.hub("stop", "all")
        shutil.rmtree(self.runtime_root, ignore_errors=True)

    def write_config(self) -> None:
        (self.runtime_root / "dev").mkdir(parents=True, exist_ok=True)
        (self.runtime_root / "logs").mkdir(parents=True, exist_ok=True)
        self.config_path.write_text(
            "\n".join(
                [
                    "[general]",
                    f"log_path={self.runtime_root / 'logs' / 'kiosk.log'}",
                    f"device_dir={self.runtime_root / 'dev'}",
                    "reconnect_interval_ms=500",
                    "event_queue_size=256",
                    "card_timeout_ms=1500",
                    "printer_timeout_ms=1500",
                    "",
                    "[scanner]",
                    "name=scanner0",
                    "type=fifo",
                    "",
                    "[card_reader]",
                    "name=card0",
                    "type=fifo",
                    "",
                    "[printer]",
                    "name=printer0",
                    "type=fifo",
                    "",
                ]
            ),
            encoding="utf-8",
        )

    def hub(self, *args: str) -> str:
        command = [
            os.environ.get("PYTHON", "python3"),
            str(DEVICE_HUB),
            "--runtime-root",
            str(self.runtime_root),
            *args,
        ]
        result = subprocess.run(
            command, cwd=REPO_ROOT, check=True, capture_output=True, text=True
        )
        return result.stdout.strip()

    def start_device(self, device: str, **options) -> dict:
        args = ["start", device]
        if "transport" not in options:
            options["transport"] = "fifo"
        for key, value in options.items():
            args.extend([f"--{key.replace('_', '-')}", str(value)])
        return json.loads(self.hub(*args))

    def stop_device(self, device: str) -> None:
        self.hub("stop", device)

    def control(self, device: str, command: str) -> dict:
        return json.loads(self.hub("control", device, command))

    def start_daemon(self) -> None:
        stdout_path = self.runtime_root / "logs" / "daemon.stdout.log"
        self.daemon_stdout = stdout_path.open("ab")
        daemon = subprocess.Popen(
            [str(BIN_PATH), "-c", str(self.config_path)],
            cwd=REPO_ROOT,
            stdout=self.daemon_stdout,
            stderr=subprocess.STDOUT,
            start_new_session=True,
        )
        self.daemon = daemon
        time.sleep(0.2)
        if daemon.poll() is not None:
            raise RuntimeError(stdout_path.read_text(encoding="utf-8"))

    def require_daemon(self) -> subprocess.Popen:
        daemon = self.daemon
        if daemon is None:
            raise AssertionError("daemon process is not running")
        return daemon

    def stop_daemon(self) -> None:
        if self.daemon is None:
            if self.daemon_stdout is not None:
                self.daemon_stdout.close()
                self.daemon_stdout = None
            return
        if self.daemon.poll() is None:
            self.daemon.send_signal(signal.SIGTERM)
            self.daemon.wait(timeout=10)
        self.daemon = None
        if self.daemon_stdout is not None:
            self.daemon_stdout.close()
            self.daemon_stdout = None

    def read_logs(self) -> list[dict]:
        if not self.log_file.exists():
            return []
        return [
            json.loads(line)
            for line in self.log_file.read_text(encoding="utf-8").splitlines()
            if line.strip()
        ]

    def wait_for_log(self, timeout: float = 10.0, **expected) -> dict:
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            for record in self.read_logs():
                if all(record.get(key) == value for key, value in expected.items()):
                    return record
            time.sleep(0.1)
        raise AssertionError(f"log entry not found: {expected}")
