# Home Intruder Safety System

A three-node ESP32 system that treats a door opening as an intrusion unless a passcode was entered first. The hub adds camera, motion and sound checks to judge whether someone is inside without authorisation.

**Status** — Prototype firmware for all three boards. Hardware and live radio behavior remain unverified. See the [software plan](SOFTWARE_PLAN.md) and [build and bench guide](FIRMWARE.md).

## Hardware handoff

The integration branch is `feature/esp32-security-panel`. Before the pull request
merges, get it from an existing clean clone with

```sh
git fetch origin
git switch feature/esp32-security-panel
git pull --ff-only origin feature/esp32-security-panel
```

For a new checkout use
`git clone --branch feature/esp32-security-panel https://github.com/ShashankGowda0509/Home-Security-System.git`.
After merge, use the updated main branch.

1. Install Python 3 and run `python -m pip install platformio` from the project directory.
2. Follow the [provisioning steps](FIRMWARE.md#provisioning). The first upload
   reports the station MAC and stops by design. Map **outside** to the LCD
   board, **door** to the reed switch board and **hub** to the ESP32-CAM.
3. Generate one shared configuration on one workstation with `python configure.py`.
   Use exactly six digits. Clean, rebuild and upload all three boards from that
   same configuration. Different generated peer keys will prevent communication.
4. Start with the buzzer disconnected. The PDF and README disagree about the
   driver. Confirm GPIO12 control with the hardware team before connecting it.
   Run the [local acceptance tests](FIRMWARE.md#bench-acceptance-tests) first.
5. Add [Adafruit IO](ADAFRUIT.md) and [vision](FIRMWARE.md#optional-cloud-vision)
   separately. Cloud credentials are not part of the checkout. Keep private
   headers, account keys, entry codes and configured firmware binaries out of Git
   and PR comments. The account owner can configure and flash the hub locally.

When reporting results include the commit, board model, environment name,
test case, expected and observed behavior. Redact credentials and MAC addresses.

## Live remote monitoring on a laptop

Run the following in the repository with Python 3.10+ and the project Adafruit IO
credentials configured as described in the [monitor guide](ADAFRUIT.md#live-laptop-dashboard).

```sh
python -m pip install paho-mqtt==2.1.0
python dashboard.py
```

Open [HomeEntry Live](http://127.0.0.1:8766/) and click **Enable sound**.
The server binds only to this computer. Keep it running and leave the tab open.
**Demo** opens a separate simulation. Opening the HTML file directly always runs
the demo. Physical reset and entry authorization remain on the local hub.

## Phone panel

Open the [interactive demo](web/index.html), select **Test alarm**, enter the
demo password **123456** and press **Turn off alarm**. The provisioned hub
serves the live page over its own local Wi-Fi network. See the
[phone setup guide](FIRMWARE.md#phone-security-panel) before using it.

## Optional Adafruit IO monitoring

Follow the [Adafruit IO guide](ADAFRUIT.md) to publish door and alarm status, intrusion alerts, sensor counts and uptime over MQTT with TLS. Publishing is disabled until a private configuration is present. Alarm reset stays local. For optional intrusion email, use the [hosted Action or Python notifier](ADAFRUIT.md#email-alerts).

## Architecture

```mermaid
flowchart LR
    U[Phone] -- Bluetooth passcode --> N1[Node 1: Outside door<br/>ESP32 + LCD + button]
    U -- Local Wi-Fi panel --> H
    N1 -- ESP-NOW --> H[Node 3: Hub<br/>ESP32-CAM + PIR + sound + buzzer]
    N2[Node 2: Door<br/>ESP32 + reed + vibration] -- ESP-NOW --> H
    H -- MQTT over TLS --> A[Adafruit IO feeds]
    H -- Wi-Fi / HTTPS --> G[Groq vision API]
```

## Hardware

| Node | Board | Peripherals |
|---|---|---|
| 1. Outside door | ESP32 DevKit (original ESP32) | 16x2 I2C LCD, push button, two 4.7 k resistors |
| 2. Door, inside face | ESP32 DevKit | Magnetic reed switch, SW-420 vibration module |
| 3. Hub | AI Thinker ESP32-CAM | HC-SR501 PIR, LM393 sound module, buzzer + NPN driver, push button |

Each node: 3.7 V Li-ion cell, TP4056 charger with protection, HW-432 boost set to 5.0 V.

## Pin map

Full diagrams: `intruder_system_wiring.pdf`

| Node | Signal | GPIO |
|---|---|---|
| 1 | LCD SDA / SCL (direct) | 21 / 22 |
| 1 | Push button to GND | 33 |
| 2 | Reed switch to GND | 33 |
| 2 | Vibration DO | 32 |
| 3 | PIR OUT | 13 |
| 3 | Sound DO | 14 |
| 3 | Buzzer driver | 12 |
| 3 | Push button to GND | 15 |

## Firmware behavior

1. Node 1 forwards the code to the hub. The hub requires a recent closed-door report before granting one entry for 30 s.
2. Door opens inside the window: authorised entry.
3. Door opens outside the window: intrusion, buzzer on.
4. Three wrong passcodes cause a 60 s lockout. Close the door and submit the correct code to reset an alarm. Reset does not grant entry.
5. The hub button grants one exit for 30 s.
6. Motion, sound and vibration are logged. Optional vision reports person presence during an alarm. None of these signals authorize entry or clear alarms.

Sensor weighting and deep sleep are deferred until hardware testing.

## Vision API

- Provider: Groq (`https://api.groq.com/openai/v1/chat/completions`)
- Model: `qwen/qwen3.8-27b` (check Groq's vision docs before coding, as models change)
- Optional capture on alarm and subsequent motion, at most once per 30 s.
- Keep the API key in the ignored `include/vision_secrets.h`.

## Power notes

- The HW-432 uses the XL6009, which is weak near battery voltage. Test each node under Wi-Fi load with the cell at about 3.5 V. If it resets, use an MT3608 or a fixed 5 V boost module.
- Set the output to 5.0 V with a multimeter before connecting any board.
- Power the hub from a 5 V adapter for continuous use.

## Known limitations

- The LCD runs at 5 V without a level shifter. Remove the backpack's SDA/SCL pull-ups and add 4.7 k pull-ups to 3V3. A 3.3 V high is slightly below the backpack chip's rated threshold, so test it.
- Images of the home are sent to a third-party service.
- No alert or detection if power fails. Cloud checks stop if the internet drops.
- The outside node is physically exposed to tampering.
- ESP-NOW peers must be on the router's Wi-Fi channel.
- Classic Bluetooth serial does not work with iPhones.

## Next steps

- [ ] Bench test power on each node
- [ ] Test each sensor on its own
- [ ] Verify ESP-NOW acknowledgments, dropouts and reboots on boards
- [ ] Verify Bluetooth input, lockout and alarm reset on boards
- [ ] Test optional camera capture and Groq with a non-private test image
- [ ] Measure event latency and battery drain
