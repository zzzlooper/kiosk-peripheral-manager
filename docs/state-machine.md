# State Machine

Each peripheral follows the same high-level state machine:

```text
INIT -> DISCOVERED -> CONNECTING -> ONLINE -> ERROR -> RETRY_WAIT -> CONNECTING
                                  \-> DISCONNECTED -> RETRY_WAIT
```

## State meaning

- `INIT`
  Peripheral is registered but not yet observed in the runtime device directory.
- `DISCOVERED`
  A runtime path exists and a connection attempt can begin.
- `CONNECTING`
  The worker thread is opening the selected transport endpoint.
- `ONLINE`
  The file descriptor is live and the worker is processing I/O.
- `ERROR`
  A connect/read/write/poll failure occurred.
- `RETRY_WAIT`
  The daemon is waiting for the reconnect interval before retrying.
- `DISCONNECTED`
  The hotplug layer reported that the runtime path disappeared.

## Recovery rules

- If the path still exists after an I/O failure, the worker transitions to `RETRY_WAIT` and reconnects.
- If the path is gone, the worker stays logically disconnected until `inotify` sees the device again.
- In-flight printer and card requests are requeued on disconnect so they can be retried after reconnect.
