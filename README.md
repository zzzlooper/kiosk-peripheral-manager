# kiosk-peripheral-manager

`kiosk-peripheral-manager` is a Linux C daemon that simulates a kiosk terminal peripheral stack. It manages a barcode scanner, card reader, and printer; watches a runtime device directory for hotplug events; processes device I/O concurrently; emits structured JSON logs; and includes Python-based fault-injection mocks and tests.

This is intentionally a userspace systems project, not a kernel-driver project. It demonstrates Linux/POSIX daemon design, threading, file descriptor handling, reconnect logic, service lifecycle, observability, and automated failure testing. It does not claim real USB enumeration or physical hardware debugging.

## Architecture

```text
                    +----------------------+
                    |     supervisor       |
                    |   app lifecycle      |
                    +----------+-----------+
                               |
                +--------------+--------------+
                |                             |
        +-------v--------+            +-------v--------+
        | hotplug watcher|            | event dispatcher|
        |   inotify      |            | central queue   |
        +-------+--------+            +-------+--------+
                |                             |
     +----------+-----------+---------+-------+----------+
     |                      |         |                  |
+----v----+            +----v----+ +--v------+     +-----v-----+
| scanner |            |  card   | | printer |     | JSON logs |
| thread  |            | thread  | | thread  |     | + tests   |
+---------+            +---------+ +---------+     +-----------+
```

## Features

- C daemon built with POSIX threads, `poll`, PTYs, Unix sockets, `inotify`, and structured state transitions.
- Simulated peripherals:
  - Scanner with `SCAN:<payload>\n` frames.
  - Card reader with `REQ:AUTH` / `RESP:*` frames.
  - Printer with `PRINT` / `ACK` / `ERR` frames.
- The daemon includes PTY, Unix-socket, and FIFO transport codepaths. The checked-in demo and tests use FIFO-backed mock devices because this environment restricts PTY allocation and AF_UNIX bind operations.
- Automatic device discovery from a runtime directory such as `/tmp/kiosk/dev`.
- Reconnect and retry handling when devices disappear and reappear.
- JSON line logging for state changes, hotplug, parse failures, request/response flow, and printer job outcomes.
- Python mocks, demo scripts, and integration tests for disconnects, malformed frames, queue retry, and startup recovery.
- Included `systemd` unit and example `udev` rules for a production-style deployment story.

## Runtime Model

The daemon watches a runtime device directory. The default mock peripherals create stable device directories there:

```text
/tmp/kiosk/dev/
  scanner0/
    out
  card0/
    in
    out
  printer0/
    in
    out
```

When an entry appears, the daemon treats it as a hotplug event and connects. When it disappears, it transitions the device offline and retries on reappearance.

Scanner payloads can drive higher-level behavior:

- `SCAN:QR-12345` logs a scan.
- `SCAN:PAY:1500:TXN-42` queues a card authorization request.
- An approved card response triggers a receipt print job.
- `SCAN:PRINT:hello` queues a direct print job.

## Build

```bash
make
make debug
make test
```

## Run Locally

Prepare runtime directories:

```bash
./scripts/setup_runtime.sh
```

Start the daemon plus initial scanner and printer mocks:

```bash
./scripts/start_demo.sh
```

Start the card reader later:

```bash
python3 mocks/device_hub.py start card --mode ok --delay 0
```

Drive events:

```bash
python3 mocks/device_hub.py control scanner "SEND QR-12345"
python3 mocks/device_hub.py control scanner "SEND PAY:2500:TXN-100"
python3 mocks/device_hub.py control scanner "RAW BROKEN\n"
```

Inspect logs:

```bash
./scripts/collect_logs.sh
```

Run the full scripted demo scenario:

```bash
python3 mocks/scenario_runner.py demo
```

Stop everything:

```bash
./scripts/stop_demo.sh
```

## Example Logs

```json
{"ts":"2026-03-23T12:10:11.421Z","level":"INFO","component":"hotplug","event":"device_added","device":"scanner0","path":"/tmp/kiosk/dev/scanner0"}
{"ts":"2026-03-23T12:10:11.445Z","level":"INFO","component":"scanner","event":"connected","device":"scanner0","path":"/tmp/kiosk/dev/scanner0"}
{"ts":"2026-03-23T12:10:15.102Z","level":"INFO","component":"scanner","event":"scan_received","device":"scanner0","payload":"PAY:2500:TXN-100"}
{"ts":"2026-03-23T12:10:20.893Z","level":"ERROR","component":"printer","event":"write_failed","device":"printer0","job_id":"2","errno":"Broken pipe"}
{"ts":"2026-03-23T12:10:20.894Z","level":"INFO","component":"printer","event":"transition","device":"printer0","from":"ONLINE","to":"RETRY_WAIT","reason":"retry_after_disconnect"}
```

## Tests

Integration tests live under [tests/](/home/a/Projects/kiosk-peripheral-manager/tests):

- `test_startup_recovery.py`: daemon starts after devices already exist and rediscovers them.
- `test_reconnect.py`: scanner disconnect/reconnect does not kill the service.
- `test_bad_frames.py`: malformed scanner frame is rejected and logged without crashing.
- `test_printer_queue.py`: printer disconnect during a queued receipt causes retry after reconnection.

Run them with:

```bash
make test
```

## systemd And udev

- Example unit: [config/systemd/kiosk-peripheral-manager.service](/home/a/Projects/kiosk-peripheral-manager/config/systemd/kiosk-peripheral-manager.service)
- Example rules: [config/udev/99-kiosk-peripherals.rules](/home/a/Projects/kiosk-peripheral-manager/config/udev/99-kiosk-peripherals.rules)

In this demo, scripts create stable device directories and FIFO endpoints in `/tmp/kiosk/dev`. In a production setup, `udev` would be responsible for stable names and permissions on real devices.

## Limitations

- No real USB enumeration or kernel driver work.
- No electrical or protocol-level hardware debugging.
- The `udev` rules are deployment examples, not active in the mock demo.
- The daemon models simple text protocols by design; it is not implementing a real card or printer vendor protocol stack.
- The default repo demo uses FIFOs for portability inside restricted environments; PTY and Unix-socket codepaths remain available in the daemon for less constrained hosts.

## What Would Change With Real Hardware

- Replace PTY/socket mocks with real `/dev/tty*`, `/dev/hidraw*`, or vendor service endpoints.
- Use `udev` rules for stable naming, permissions, and ownership instead of demo-created entries.
- Add real protocol framing, checksums, vendor-specific retries, and richer metrics.
- Add service hardening in the `systemd` unit for production deployment.
