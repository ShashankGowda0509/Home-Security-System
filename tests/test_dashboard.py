import unittest
import base64
from dashboard import Monitor


class MonitorTests(unittest.TestCase):
    def setUp(self):
        self.m = Monitor()

    def event(self, name, value, event="01", second=1):
        self.m.update(name, dict(id=event, value=value,
                                 created_at=f"2026-01-01T00:00:{second:02}Z"))

    def test_independent_events(self):
        self.event("alert", 1)
        self.event("door", "1")
        self.event("alarm", 0)
        self.event("alert", "1", "02", 2)
        self.event("alert", "0", "03", 3)
        self.assertEqual(self.m.snapshot()["alert"]["id"], "02")
        self.assertEqual(self.m.snapshot()["door"]["value"], 1)
        self.assertEqual(self.m.snapshot()["alarm"]["value"], 0)

    def test_history_cannot_revert_newer_data(self):
        self.event("door", "-1", "03", 3)
        self.event("door", "0", "02", 2)
        self.event("alarm", "incorrect")
        self.assertEqual(self.m.snapshot()["door"]["value"], -1)
        self.assertNotIn("alarm", self.m.snapshot())

    def test_partner_warning_is_independent_of_alarm(self):
        self.event("warning", "WARNING: motion detected")
        self.event("warning", "WARNING: loud noise detected", "02", 2)
        self.event("warning", "OK", "03", 3)
        state = self.m.snapshot()
        self.assertEqual(state["warning"]["value"], "WARNING: loud noise detected")
        self.assertNotIn("alarm", state)
        self.assertNotIn("alert", state)

    def test_hub_button_and_out_of_order_replay(self):
        self.event("warning", "WARNING: person detected (camera)", "01")
        self.assertEqual(self.m.snapshot()["alarm"]["value"], 1)
        self.event("warning", "Alarm silenced by hub button", "03", 3)
        self.event("warning", "INTRUDER: door opened without passcode", "02", 2)
        state = self.m.snapshot()
        self.assertEqual(state["alarm"]["value"], 0)
        self.assertEqual(state["warning"]["id"], "02")
        self.event("warning", "WARNING: person detected (camera + motion)", "04", 4)
        self.assertEqual(self.m.snapshot()["alarm"]["value"], 1)
        self.event("warning", "Mode: In Home", "05", 5)
        self.assertEqual(self.m.snapshot()["alarm"]["value"], 0)
        self.event("warning", "INTRUDER: door opened without passcode", "06", 6)
        self.event("warning", "Alarm timed out", "07", 7)
        self.assertEqual(self.m.snapshot()["alarm"]["value"], 0)

    def test_camera_update_wakes_waiting_browser(self):
        import threading
        import time
        since = str(self.m.snapshot()["revision"])
        data = base64.b64encode(b"\xff\xd8\xffcamera\xff\xd9").decode()
        timer = threading.Timer(.05, self.event, args=("photo", data))
        start = time.monotonic()
        timer.start()
        state = self.m.snapshot(since)
        timer.join()
        self.assertLess(time.monotonic() - start, 1.0)
        self.assertEqual(state["photo"]["id"], "01")
        self.assertNotEqual(str(state["revision"]), since)

    def test_camera_data_is_separate_and_ordered(self):
        data = b"\xff\xd8\xff" + b"camera" + b"\xff\xd9"
        encoded = base64.b64encode(data).decode()
        self.event("photo", encoded, "02", 2)
        self.event("photo", encoded, "02b", 2)
        self.event("photo", "not a JPEG", "03", 3)
        self.event("photo", "data:image/jpeg;base64," + encoded, "01", 1)
        self.assertEqual(self.m.photo("02"), data)
        self.assertEqual(self.m.photo("01"), data)
        self.assertIsNone(self.m.photo("02b"))
        self.assertNotIn(encoded, str(self.m.snapshot()))
        self.event("photo", encoded, "04", 4)
        self.assertEqual(self.m.photo("02"), data)
        self.event("photo", encoded, "03", 3)
        self.event("photo", encoded, "00", 0)
        self.assertEqual([p["id"] for p in self.m.snapshot()["photos"]], ["04", "03", "02"])
        self.assertEqual(self.m.snapshot()["photo"]["id"], "04")
        self.assertIsNone(self.m.photo("01"))
        self.assertNotIn("alarm", self.m.snapshot())

    def test_no_fake_heartbeat(self):
        self.event("motion", "TEST simulated motion=1 vibration=0 sound=0 abc")
        self.assertNotIn("test", self.m.snapshot())
        self.assertNotIn("motion", self.m.snapshot())
        self.event("motion", "motion=2 vibration=0 sound=1 uptime=130s")
        self.assertIn("motion", self.m.snapshot())
