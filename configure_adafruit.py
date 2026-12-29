"""Create private, hub-only Adafruit IO settings. No network requests."""
import json
import re
import sys
from getpass import getpass
from pathlib import Path

INCLUDE = Path(__file__).resolve().parent / "include"


def settings(username, key, network=None):
    if not re.fullmatch(r"[a-zA-Z0-9_-]{1,64}", username):
        raise ValueError("Check the Adafruit IO username.")
    if not re.fullmatch(r"aio_[a-zA-Z0-9_-]{16,100}", key):
        raise ValueError("Enter the newly generated Adafruit IO key.")
    values = {"aioUser": username, "aioKey": key}
    if network is not None:
        ssid, password = network
        if not 1 <= len(ssid.encode()) <= 32 or not 8 <= len(password.encode()) <= 63:
            raise ValueError("Check the router name and Wi-Fi password lengths.")
        if not ssid.isprintable() or not password.isprintable():
            raise ValueError("Use printable Wi-Fi settings.")
        values.update(ssid=ssid, wifiPassword=password)
    lines = ["#pragma once"]
    if network is not None:
        lines.append("#if !ENABLE_VISION")
        for name in ("ssid", "wifiPassword"):
            lines.append(f"constexpr char {name}[] = {json.dumps(values.pop(name), ensure_ascii=False)};")
        lines.append("#endif")
    else:
        lines.extend(["#if !ENABLE_VISION", '#error "Run configure_adafruit.py again to add Wi-Fi settings"', "#endif"])
    for name, value in values.items():
        lines.append(f"constexpr char {name}[] = {json.dumps(value)};")
    return "\n".join(lines) + "\n"


def main():
    if not sys.stdin.isatty():
        raise SystemExit("Run in an interactive terminal for hidden password input.")
    target = INCLUDE / "adafruit_secrets.h"
    if target.exists():
        raise SystemExit("Private settings already exist. Move them outside the repository before reconfiguring.")
    config = INCLUDE / "secrets.h"
    if not config.exists():
        raise SystemExit("Run configure.py with your board MAC addresses first.")
    vision = re.search(r"^#define\s+ENABLE_VISION\s+1\b", config.read_text(), re.M)
    saved = INCLUDE.parent / "adafruit.local.json"
    if saved.exists():
        account = json.loads(saved.read_text(encoding="utf-8"))
        username, key = account["username"], account["key"]
        print("Using locally saved Adafruit IO credentials.")
    else:
        username = input("Adafruit IO username: ").strip()
        key = getpass("Adafruit IO key (hidden): ").strip()
    network = None
    if vision:
        print("Using router settings from vision_secrets.h.")
    else:
        network = input("2.4 GHz router SSID: "), getpass("Router password (hidden): ")
    try:
        content = settings(username, key, network)
    except ValueError as exc:
        raise SystemExit(str(exc)) from None
    with target.open("x", encoding="utf-8") as output:
        output.write(content)
    print("Local settings created. Rebuild the hub. No credentials were sent.")


if __name__ == "__main__":
    main()
