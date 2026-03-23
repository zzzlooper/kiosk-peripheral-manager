# Architecture

`kiosk-peripheral-manager` is a userspace Linux daemon that supervises three peripherals under a kiosk-style runtime model:

- scanner
- card reader
- printer

## Main threads

- Main thread:
  owns startup, signal handling, shutdown ordering, and peripheral registration.
- Hotplug thread:
  watches the runtime device directory with `inotify` and updates device presence.
- Dispatcher thread:
  consumes parsed events from a bounded queue and applies business routing.
- Peripheral threads:
  one thread per device type, responsible for blocking I/O, parse/serialize work, and reconnect loops.

## Device simulation

- The daemon supports PTY, Unix-socket, and FIFO transports.
- The checked-in demo uses FIFO-backed device directories under `/tmp/kiosk/dev`.
- Mock processes publish stable paths there and the daemon treats those entries like a simplified `udev` output layer.

## Data flow

1. A mock device creates a runtime entry.
2. `inotify` detects it and marks the peripheral discovered.
3. The corresponding worker thread transitions to `CONNECTING`.
4. The worker opens the selected transport endpoint and moves to `ONLINE`.
5. Incoming frames are parsed and converted into internal events.
6. The dispatcher logs the event and triggers actions: card auth requests or printer job queueing.
7. Disconnects or write failures move the device to retry/disconnected states.

## Observability

- JSON line logs are written to the configured log file.
- State transitions are explicit and logged.
- Parse failures include the raw frame and reason.
- Hotplug, request, response, and job result events are all observable.
