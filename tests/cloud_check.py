"""Opt-in private Adafruit IO connectivity check. Never posts to alarm feeds."""
import argparse
import getpass
import http.client
import json
from pathlib import Path
import secrets
import threading
import time
from urllib.parse import quote

import paho.mqtt.client as mqtt


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--publish-test", action="store_true",
                     help="Write one labeled test to security-motion and verify it over HTTPS")
    cli.add_argument("--websockets", action="store_true", help="Use secure WebSockets on port 443")
    args = cli.parse_args()
    path = Path(__file__).resolve().parents[1] / "adafruit.local.json"
    if path.exists():
        account = json.loads(path.read_text(encoding="utf-8"))
        user, key = account["username"], account["key"]
    else:
        user = input("Adafruit IO username: ").strip()
        key = getpass.getpass("Adafruit IO key: ").strip()
    if not user or not all(c.isalnum() or c in "_-" for c in user):
        raise SystemExit("Invalid username")

    def read(endpoint):
        connection = http.client.HTTPSConnection("io.adafruit.com", timeout=10)
        try:
            connection.request("GET", "/api/v2/" + quote(user) + endpoint, headers={"X-AIO-Key": key})
            response = connection.getresponse()
            if response.status != 200:
                raise SystemExit(f"Adafruit IO returned HTTP {response.status}")
            return json.loads(response.read())
        finally:
            connection.close()

    expected = {"security-" + suffix for suffix in ["alert", "alarm", "door", "motion"]}
    private = {f["key"] for f in read("/feeds") if f["visibility"] == "private"}
    if not expected <= private:
        raise SystemExit("Missing private feeds: " + ", ".join(sorted(expected - private)))
    print("Verified four private feeds")
    if not args.publish_test:
        return

    connected = threading.Event()
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2,
                         transport="websockets" if args.websockets else "tcp")
    client.username_pw_set(user, key)
    client.tls_set()
    client.connect_timeout = 8

    def ready(client, userdata, flags, reason, properties):
        if not reason.is_failure:
            connected.set()

    client.on_connect = ready
    marker = "TEST simulated motion=1 vibration=0 sound=0 " + secrets.token_hex(4)
    client.connect("io.adafruit.com", 443 if args.websockets else 8883)
    client.loop_start()
    try:
        if not connected.wait(10):
            raise SystemExit("MQTT connection not confirmed")
        receipt = client.publish(user + "/feeds/security-motion", marker, qos=1)
        receipt.wait_for_publish(timeout=10)
        if not receipt.is_published():
            raise SystemExit("Publish not confirmed")
    finally:
        client.disconnect()
        client.loop_stop()
    for _ in range(4):
        if any(row["value"] == marker for row in read("/feeds/security-motion/data?limit=10")):
            print("Simulated activity published via MQTT and verified via HTTPS")
            return
        time.sleep(2)
    raise SystemExit("Test record not found")


if __name__ == "__main__":
    main()
