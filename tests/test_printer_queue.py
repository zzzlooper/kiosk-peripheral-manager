from tests.common import IntegrationTestCase


class PrinterQueueTest(IntegrationTestCase):
    def test_printer_job_retries_after_disconnect(self) -> None:
        self.start_daemon()
        self.start_device("scanner", interval=0)
        self.start_device("card", mode="ok", delay=0)
        self.start_device("printer", mode="ack", delay=2.0)

        self.wait_for_log(component="scanner", event="connected", device="scanner0")
        self.wait_for_log(component="card_reader", event="connected", device="card0")
        self.wait_for_log(component="printer", event="connected", device="printer0")

        self.control("scanner", "SEND PAY:1500:TXN-42")
        queued = self.wait_for_log(component="dispatcher", event="print_job_queued")

        self.stop_device("printer")
        self.wait_for_log(
            component="hotplug", event="device_removed", device="printer0"
        )

        self.start_device("printer", mode="ack", delay=0)
        self.wait_for_log(component="printer", event="connected", device="printer0")
        self.wait_for_log(
            component="printer", event="job_acknowledged", job_id=queued["job_id"]
        )
