"""Verify private feed access and MQTT subscriptions without publishing."""
import http.client
import json
from pathlib import Path
import sys
import threading

import paho.mqtt.client as mqtt

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from dashboard import FEEDS
from notify import account


def main():
    user, key = account()
    connection = http.client.HTTPSConnection("io.adafruit.com", timeout=10)
    try:
        connection.request("GET", f"/api/v2/{user}/feeds", headers={"X-AIO-Key": key})
        response = connection.getresponse()
        if response.status != 200:
            raise SystemExit(f"Adafruit IO returned HTTP {response.status}")
        private = {f["key"] for f in json.loads(response.read()) if f["visibility"] == "private"}
    finally:
        connection.close()
    missing = set(FEEDS.values()) - private
    if missing:
        raise SystemExit("Missing private feeds: " + ", ".join(sorted(missing)))
    print(f"Verified {len(FEEDS)} private feeds")

    ready = threading.Event()
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
    client.username_pw_set(user, key)
    client.tls_set()
    client.connect_timeout = 8

    def connected(client, userdata, flags, reason, properties):
        if not reason.is_failure:
            client.subscribe([(f"{user}/feeds/{feed}/json", 1) for feed in FEEDS.values()])

    def subscribed(client, userdata, mid, reasons, properties):
        if len(reasons) == len(FEEDS) and not any(r.is_failure for r in reasons):
            ready.set()

    client.on_connect = connected
    client.on_subscribe = subscribed
    client.connect("io.adafruit.com", 8883)
    client.loop_start()
    try:
        if not ready.wait(12):
            raise SystemExit("MQTT subscriptions not confirmed")
        print("MQTT subscriptions confirmed")
    finally:
        client.disconnect()
        client.loop_stop()


if __name__ == "__main__":
    main()
