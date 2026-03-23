# Demo Walkthrough

This is the shortest demo that shows the full systems story.

The repository defaults to FIFO-backed mock devices because that transport works reliably in constrained environments. The daemon still supports PTY and Unix-socket transports in code.

## Manual demo

1. Start runtime and daemon:

```bash
./scripts/start_demo.sh
```

2. Show initial hotplug and connect logs:

```bash
./scripts/collect_logs.sh 50
```

3. Send a normal scan:

```bash
python3 mocks/device_hub.py control scanner "SEND QR-12345"
```

4. Start the card reader:

```bash
python3 mocks/device_hub.py start card --mode ok --delay 0
```

5. Trigger a payment flow from the scanner:

```bash
python3 mocks/device_hub.py control scanner "SEND PAY:2500:TXN-100"
```

6. Take the printer offline mid-job:

```bash
python3 mocks/device_hub.py control printer "DELAY 3.0"
python3 mocks/device_hub.py control scanner "SEND PAY:3000:TXN-101"
sleep 1
./scripts/inject_printer_offline.sh
```

7. Bring the printer back:

```bash
python3 mocks/device_hub.py start printer --mode ack --delay 0
```

8. Inject a malformed frame:

```bash
./scripts/inject_bad_frame.sh scanner "BROKEN\n"
```

9. Stop everything:

```bash
./scripts/stop_demo.sh
```

## Automated demo

```bash
python3 mocks/scenario_runner.py demo
```
