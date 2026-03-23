from tests.common import IntegrationTestCase


class ReconnectTest(IntegrationTestCase):
    def test_scanner_disconnect_and_reconnect(self) -> None:
        self.start_daemon()
        self.start_device("scanner", interval=0)

        self.wait_for_log(component="scanner", event="connected", device="scanner0")
        self.stop_device("scanner")
        self.wait_for_log(
            component="hotplug", event="device_removed", device="scanner0"
        )

        self.start_device("scanner", interval=0)
        self.wait_for_log(component="hotplug", event="device_added", device="scanner0")
        self.wait_for_log(component="scanner", event="connected", device="scanner0")
