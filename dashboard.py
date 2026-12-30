"""Loopback-only HomeEntry monitor. No cloud credentials are served to browsers."""
from datetime import datetime
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import base64
import http.client
import json
import re
import threading
import time

import paho.mqtt.client as mqtt
from notify import ROOT, account

FEEDS = {"warning": "intruder-alert", "alert": "security-alert", "alarm": "security-alarm",
         "door": "security-door", "motion": "security-motion", "photo": "intruder-photo"}
PORT = 8766
WEB = ROOT / "web"
HUB_RESETS = {
    "Alarm silenced by hub button", "Alarm timed out",
    "Mode: In Home", "Mode: Outside Home (armed in 60 s)",
    "Hub started: In Home", "Hub started: Outside Home",
}


class Monitor:
    def __init__(self):
        self.lock = threading.Condition()
        self.revision = 0
        self.records = {}
        self.frames = []
        self.connected = threading.Event()
        self.sync = threading.Event()
        self.synced = 0

    def update(self, name, row):
        # Both MQTT JSON and HTTPS history carry a timestamp and unique record id.
        if name not in FEEDS:
            return
        value = str(row["value"]).strip()
        stamp = datetime.fromisoformat(row["created_at"].replace("Z", "+00:00")).timestamp()
        if name == "warning" and value in HUB_RESETS:
            name, value = "alarm", 0
        elif name == "photo":
            if len(value) > 1024 * 1024:
                return
            try:
                jpeg = base64.b64decode("".join(value.removeprefix("data:image/jpeg;base64,").split()), validate=True)
            except ValueError:
                return
            if not jpeg.startswith(b"\xff\xd8\xff") or not jpeg.endswith(b"\xff\xd9"):
                return
            self.add_frame(str(row["id"]), stamp, jpeg)
            return
        elif name == "warning":
            if not re.match(r"^(WARNING|ALERT|INTRUDER|INTRUSION)\b", value, re.I) and value != "1":
                return
            value = "Sensor alert" if value == "1" else " ".join(value.split())[:140]
        elif name == "alert":
            if value != "1":
                return
            value = str(row["id"])
        elif name == "motion" and value.startswith("TEST simulated "):
            name, value = "test", "Simulated activity"
        elif name == "motion":
            if not re.fullmatch(r"motion=\d+ vibration=\d+ sound=\d+ uptime=\d+s", value):
                return  # simulated cloud checks must not make an idle hub look online
        elif value in ("0", "1") or (name == "door" and value == "-1"):
            value = int(value)
        else:
            return
        changes = {name: value}
        # These two messages follow setAlarm(true) in MasterNode.
        if name == "warning" and value in (
            "WARNING: person detected (camera)", "WARNING: person detected (camera + motion)",
            "INTRUDER: door opened without passcode",
        ):
            changes["alarm"] = 1
        with self.lock:
            for field, data in changes.items():
                previous = self.records.get(field)
                if previous and (stamp, str(row["id"])) <= (previous["at"], previous["id"]):
                    continue
                self.records[field] = {"value": data, "at": stamp, "id": str(row["id"])}
                self.revision += 1
                self.lock.notify_all()

    def add_frame(self, record_id, stamp, jpeg):
        with self.lock:
            # History may return the same capture with a different ID.
            for meta, data in self.frames:
                if meta["id"] == record_id or (meta["at"] == stamp and data == jpeg):
                    return
            meta = {"value": "JPEG", "at": stamp, "id": record_id}
            self.frames.append((meta, jpeg))
            self.frames.sort(key=lambda item: (item[0]["at"], item[0]["id"]), reverse=True)
            if len(self.frames) > 3 and self.frames.pop()[0] is meta:
                return
            self.records["photo"] = self.frames[0][0]
            self.revision += 1
            self.lock.notify_all()

    def photo(self, record_id):
        with self.lock:
            return next((data for meta, data in self.frames if meta["id"] == record_id), None)

    def snapshot(self, since=None):
        with self.lock:
            if since == str(self.revision):
                self.lock.wait(timeout=8)
            return dict(self.records, online=self.connected.is_set(),
                        photos=[meta for meta, _ in self.frames],
                        synced=self.synced, now=time.time(), revision=self.revision)

    def history(self, user, key):
        conn = http.client.HTTPSConnection("io.adafruit.com", timeout=8)
        try:
            for name, feed in FEEDS.items():
                limit = {"warning": 20, "alert": 20, "photo": 3}.get(name, 1)
                conn.request("GET", f"/api/v2/{user}/feeds/{feed}/data?limit={limit}",
                             headers={"X-AIO-Key": key})
                response = conn.getresponse()
                if response.status == 404 and name in ("warning", "photo"):
                    response.read()
                    continue
                if response.status != 200:
                    raise OSError("History unavailable")
                # Newest first so a reset is known before replaying older warnings.
                for row in json.loads(response.read()):
                    self.update(name, row)
            self.synced = time.time()
        finally:
            conn.close()

    def refresh(self, user, key):
        while True:
            self.sync.clear()
            try:
                self.history(user, key)
            except (OSError, http.client.HTTPException, ValueError, TypeError, KeyError, AttributeError):
                print("History unavailable. Retrying.", flush=True)
            self.sync.wait(60 if self.connected.is_set() else 15)
            time.sleep(1)

    def start(self, user, key):
        topics = {f"{user}/feeds/{feed}/json": name for name, feed in FEEDS.items()}

        def connect(client, userdata, flags, reason, properties):
            if not reason.is_failure:
                client.subscribe([(topic, 1) for topic in topics])

        def subscribed(client, userdata, mid, reasons, properties):
            if len(reasons) == len(topics) and not any(r.is_failure for r in reasons):
                self.connected.set()
                self.sync.set()
                print("Subscribed to security feeds.", flush=True)

        def message(client, userdata, msg):
            try:
                self.update(topics[msg.topic], json.loads(msg.payload))
            except (ValueError, TypeError, KeyError, AttributeError):
                self.sync.set()

        def disconnected(client, userdata, flags, reason, properties):
            self.connected.clear()
            self.sync.set()

        client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
        client.username_pw_set(user, key)
        client.tls_set()
        client.reconnect_delay_set(5, 60)
        client.on_connect, client.on_subscribe = connect, subscribed
        client.on_message, client.on_disconnect = message, disconnected
        client.connect_async("io.adafruit.com", 8883, keepalive=30)
        client.loop_start()
        threading.Thread(target=self.refresh, args=(user, key), daemon=True).start()
        return client


class Panel(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        if self.headers.get("Host") not in (f"127.0.0.1:{PORT}", f"localhost:{PORT}"):
            return self.send_error(403)
        route = self.path.split("?")[0]
        mime = "text/html; charset=utf-8"
        if route == "/cloud" or route.startswith("/photo/"):
            if self.headers.get("X-HomeEntry") != "monitor":
                return self.send_error(403)
            if route == "/cloud":
                mime = "application/json"
                content = json.dumps(self.server.monitor.snapshot(self.headers.get("X-Since"))).encode()
            else:
                mime = "image/jpeg"
                content = self.server.monitor.photo(route[7:])
                if content is None:
                    return self.send_error(404)
        elif route in ("/", "/index.html", "/demo"):
            page = (WEB / "index.html").read_text(encoding="utf-8")
            if route == "/demo":
                page = page.replace("<main>", '<main><a href="/">← Back to live monitoring</a>')
            else:
                page = page.split("<main>")[0] + (WEB / "monitor.html").read_text(encoding="utf-8")
            content = page.encode()
        else:
            return self.send_error(404)
        self.send_response(200)
        self.send_header("Content-Type", mime)
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Content-Security-Policy", "default-src 'none'; connect-src 'self'; img-src blob:; style-src 'unsafe-inline'; script-src 'unsafe-inline'; frame-ancestors 'none'; base-uri 'none'; form-action 'none'")
        self.send_header("Content-Length", str(len(content)))
        self.end_headers()
        self.wfile.write(content)


if __name__ == "__main__":
    credentials = account()
    with ThreadingHTTPServer(("127.0.0.1", PORT), Panel) as server:
        server.monitor = Monitor()
        mqtt_client = server.monitor.start(*credentials)
        print(f"HomeEntry on http://127.0.0.1:{PORT}/", flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass
        finally:
            mqtt_client.disconnect()
            mqtt_client.loop_stop()
