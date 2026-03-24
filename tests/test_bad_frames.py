from tests.common import IntegrationTestCase


class BadFramesTest(IntegrationTestCase):
    def test_scanner_bad_frame_is_rejected_without_crashing(self) -> None:
        self.start_daemon()
        self.start_device("scanner", interval=0)

        self.wait_for_log(component="scanner", event="connected", device="scanner0")
        self.control("scanner", "RAW BROKEN\n")

        self.wait_for_log(
            component="scanner",
            event="parse_error",
            device="scanner0",
            reason="invalid_scan_frame",
        )
        self.assertIsNone(self.require_daemon().poll())
