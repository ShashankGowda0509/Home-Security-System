from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import Mock, patch
import notify


class AlertTests(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.cursor = Path(tmp.name) / "test.cursor"
        self.emails = []

    def poll(self, *values):
        rows = [{"id": str(i), "value": value} for i, value in enumerate(values)]
        notify.process(rows[::-1], self.cursor, self.emails.append)

    def test_start_empty_then_repeat_same_value(self):
        self.poll()
        self.poll("1")
        self.poll("1")
        self.poll("1", 1)
        self.assertEqual(self.emails, [1, 1])

    def test_skip_history_ignore_nonalarms_group_alerts(self):
        self.poll("1")
        self.poll("1", "TEST", "0")
        self.poll("1", "TEST", "0", "1", 1)
        self.assertEqual(self.emails, [2])

    def test_retry_after_failure(self):
        self.poll()
        with self.assertRaises(OSError):
            notify.process([{"id": "0", "value": "1"}], self.cursor,
                           Mock(side_effect=OSError("mail unavailable")))
        self.poll(1)
        self.assertEqual(self.emails, [1])

    def test_tls_self_delivery(self):
        mail = notify.message("test@example.org", "test", 2)
        self.assertEqual(mail["To"], mail["From"])
        self.assertIn("2 new", mail.get_content())
        with patch("notify.smtplib.SMTP") as smtp:
            notify.send("example.org", 587, "fake", mail)
            server = smtp.return_value.__enter__.return_value
            self.assertEqual([call[0] for call in server.method_calls],
                             ["starttls", "login", "send_message"])
        with patch("notify.smtplib.SMTP_SSL") as secure:
            notify.send("example.org", 465, "fake", mail)
            secure.return_value.__enter__.return_value.send_message.assert_called_once_with(mail)


if __name__ == "__main__":
    unittest.main()
