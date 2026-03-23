# Failure Matrix

| Scenario | Injection Method | Expected Behavior |
| --- | --- | --- |
| Device disconnect during idle | `device_hub.py stop scanner` | Hotplug removal logged, scanner thread exits cleanly, daemon stays alive |
| Device reconnect | `device_hub.py start scanner` | Hotplug add logged, scanner reconnects automatically |
| Printer disconnect during active job | Stop printer while ACK is delayed | Worker logs disconnect, requeues in-flight job, reconnect sends it again |
| Malformed scanner frame | `device_hub.py control scanner "RAW BROKEN\n"` | Parser logs `parse_error`, daemon remains online |
| Card reader timeout | Start card with `--mode timeout` | Transaction times out, timeout event logged, daemon remains online |
| Printer protocol error | Start printer with `--mode error` | Printer error log emitted, job marked failed |
| Rapid flapping | Repeated stop/start of a device | No crash, state transitions remain coherent |
| Service restart with devices already present | Start mocks first, then daemon | Startup scan rediscovers existing runtime entries |
