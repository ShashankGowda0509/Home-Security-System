"""HomeEntry email notifications. Read-only by default. Python 3.10+."""
import argparse
from email.message import EmailMessage
from email.utils import formatdate
from getpass import getpass
import http.client
import json
import os
from pathlib import Path
import re
import smtplib
import ssl
import time

ROOT = Path(__file__).resolve().parent
FEED = "security-alert"


def account():
    path = ROOT / "adafruit.local.json"
    if path.exists():
        values = json.loads(path.read_text(encoding="utf-8"))
        user, key = values["username"], values["key"]
    else:
        user = os.environ.get("AIO_USERNAME", "")
        key = os.environ.get("AIO_KEY", "")
    if not re.fullmatch(r"[A-Za-z0-9_-]+", user) or not key:
        raise SystemExit("Configure AIO_USERNAME and AIO_KEY or adafruit.local.json.")
    return user, key


def read(user, key, suffix=""):
    connection = http.client.HTTPSConnection("io.adafruit.com", timeout=12)
    try:
        connection.request("GET", f"/api/v2/{user}/feeds/{FEED}{suffix}",
                           headers={"X-AIO-Key": key})
        response = connection.getresponse()
        if response.status != 200:
            raise OSError(f"Adafruit IO HTTP {response.status}")
        return json.loads(response.read())
    finally:
        connection.close()


def process(rows, cursor, deliver):
    """One email per poll. Advance the cursor only after SMTP accepts it."""
    if not isinstance(rows, list):
        raise ValueError("Expected an Adafruit IO data list")
    latest = str(rows[0]["id"]) if rows else ""
    if cursor.exists():
        previous = cursor.read_text(encoding="ascii")
        count = 0
        for row in rows:
            if str(row["id"]) == previous:
                break
            if str(row["value"]) == "1":
                count += 1
        if count:
            deliver(count)
        if previous == latest or not latest:
            return
    # A new installation starts at the latest event, including an empty feed.
    temporary = cursor.with_suffix(".tmp")
    temporary.write_text(latest, encoding="ascii")
    temporary.replace(cursor)


def message(address, user, count):
    mail = EmailMessage()
    mail["From"] = mail["To"] = address
    mail["Date"] = formatdate(localtime=True)
    mail["Subject"] = "HomeEntry | Unauthorized door opening reported"
    mail.set_content(
        f"HomeEntry received {count} new intrusion alert(s). "
        "An opening was reported without a valid entry or exit window. "
        "Delivery may be delayed. Check the current alarm, door and activity timestamps.\n\n"
        f"https://io.adafruit.com/{user}/dashboards/home-security\n"
    )
    return mail


def send(host, port, password, mail):
    context = ssl.create_default_context()
    factory = smtplib.SMTP_SSL if port == 465 else smtplib.SMTP
    options = {"context": context} if port == 465 else {}
    with factory(host, port, timeout=15, **options) as server:
        if port == 587:
            server.starttls(context=context)
        server.login(mail["From"], password)
        server.send_message(mail)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--watch", action="store_true", help="Send alerts to the SMTP account itself")
    args = parser.parse_args()
    user, key = account()
    feed = read(user, key)
    if feed["visibility"] != "private" or not feed.get("history"):
        raise SystemExit("Use a private security-alert feed with history enabled.")
    endpoint = "/data?limit=100"
    rows = read(user, key, endpoint)
    print("Private alert feed and history accessible.", flush=True)
    if not args.watch:
        print("Read-only check complete. No email sent.")
        return
    host = os.environ.get("HOMEENTRY_SMTP_HOST", "").strip()
    address = os.environ.get("HOMEENTRY_EMAIL", "").strip()
    port = int(os.environ.get("HOMEENTRY_SMTP_PORT", "465"))
    if not host or port not in (465, 587) or not re.fullmatch(r"[^\s,;<>@]+@[^\s,;<>@]+", address):
        raise SystemExit("Set HOMEENTRY_SMTP_HOST, HOMEENTRY_EMAIL and port 465 or 587.")
    password = os.environ.get("HOMEENTRY_SMTP_PASSWORD") or getpass("SMTP app password: ")
    if not password:
        raise SystemExit("An SMTP app password is required.")
    cursor = ROOT / f".homeentry-{user}-{feed['id']}.cursor"

    def deliver(count):
        send(host, port, password, message(address, user, count))
        print("Alert accepted by the mail server.", flush=True)

    print("Watching security-alert. Press Ctrl+C to stop.", flush=True)
    while True:
        try:
            if rows is None:
                rows = read(user, key, endpoint)
            process(rows, cursor, deliver)
            delay = 15
        except (OSError, http.client.HTTPException, ValueError, KeyError, smtplib.SMTPException) as err:
            print(f"Check failed ({type(err).__name__}). Retrying in 60 seconds.", flush=True)
            delay = 60
        rows = None
        time.sleep(delay)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
