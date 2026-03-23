from tests.common import IntegrationTestCase


class StartupRecoveryTest(IntegrationTestCase):
    def test_startup_recovery_discovers_existing_devices(self) -> None:
        self.start_device("scanner", interval=0)
        self.start_device("card", mode="ok", delay=0)
        self.start_device("printer", mode="ack", delay=0)

        self.start_daemon()

        self.wait_for_log(component="scanner", event="connected", device="scanner0")
        self.wait_for_log(component="card_reader", event="connected", device="card0")
        self.wait_for_log(component="printer", event="connected", device="printer0")
