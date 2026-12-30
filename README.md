# Home Security System

A two-node IoT intruder detection system built with ESP32, ESP-NOW, AI-assisted person detection and an Adafruit IO dashboard.

**Status:** Completed · **Type:** Paid client project

## System Architecture

![Home Security System architecture and wiring](https://raw.githubusercontent.com/ShashankGowda0509/Home-Security-System/main/whole_system_diagram.png)

| Unit | Hardware | Role |
|---|---|---|
| Door node | ESP32 DevKit, 16x2 I2C LCD, push button, 2 reed switches, SW-420 vibration sensor | Passcode entry, door monitoring, mode control |
| Hub | AI Thinker ESP32-CAM, PIR sensor, sound sensor, buzzer, push button | Photos, person detection, alarm, cloud uploads |

The door node talks to the hub over encrypted ESP-NOW. The hub connects over Wi-Fi to Groq (vision model) and Adafruit IO.

## Features

- Six-digit passcode entry over Bluetooth Classic
- **In Home** and **Outside Home** modes, with a 30-second exit delay
- Instant break-in alert, buzzer and photo burst when the door is forced
- Photo upload on motion or loud noise
- AI-based person detection
- Escalating lockout after repeated wrong passcodes
- Door-left-open and door-node-offline alerts

## Operation

| Event | System response |
|---|---|
| Correct passcode | `Owner Arrived`, switches to In Home |
| 3 wrong passcodes | `Someone is entering wrong passcode`, lockout and photo |
| Door opens while Outside Home | `Door breakin`, buzzer and photos |
| Door button held for 1.5 s | Switches to Outside Home |
| Passcode entered but door not opened within 2 minutes | Re-arms automatically |

## Dashboard

Alerts and images are published to Adafruit IO over HTTPS.

| Feed | Content |
|---|---|
| `intruder-alert` | Text alerts |
| `intruder-photo` | Base64 JPEG images (feed history must be off) |

## Wiring

| Door node | GPIO |
|---|---|
| LCD SDA / SCL | 21 / 22 |
| Push button | 33 |
| Reed switches | 25, 26 |
| Vibration sensor | 32 |

| Hub | GPIO |
|---|---|
| Buzzer | 12 |
| PIR sensor | 13 |
| Sound sensor | 14 |
| Push button | 15 |

**Power:** the door node runs from a 5 V USB supply. The hub uses a single Li-ion cell with a TP4056 charger and a boost converter set to 5.0 V.

## Setup

1. Install Arduino IDE with **esp32 by Espressif Systems 3.3.x**.
2. Install the **ArduinoJson 7** and **LiquidCrystal I2C** libraries.
3. Create a `secrets.h` in each sketch folder (see below).
4. Flash `NODE1_CODE` to the ESP32 DevKit using the **Huge APP** partition scheme.
5. Flash `MasterNode` to the **AI Thinker ESP32-CAM**.
6. Create the two Adafruit IO feeds.

### Configuration

`MasterNode/secrets.h`

```cpp
#pragma once
#define WIFI_SSID   "your-wifi"
#define WIFI_PASS   "your-password"
#define GROQ_KEY    "your-groq-key"
#define AIO_USER    "your-adafruit-username"
#define AIO_KEY     "your-adafruit-key"
static const uint8_t NODE1_MAC[6] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00};  // door node
#define ESPNOW_PMK  "16-char-pmk-here"
#define ESPNOW_LMK  "16-char-lmk-here"
```

`NODE1_CODE/secrets.h`

```cpp
#pragma once
#define WIFI_SSID   "your-wifi"
#define PASSCODE    "000000"
#define BT_NAME     "DoorLock"
static const uint8_t HUB_MAC[6] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
#define ESPNOW_PMK  "16-char-pmk-here"
#define ESPNOW_LMK  "16-char-lmk-here"
```

Never commit `secrets.h`. Add it to `.gitignore`.

## Limitations

- The door is not guarded in In Home mode.
- Cloud alerts and AI detection need a working internet connection.
- Bluetooth Classic passcode entry does not work with iPhones.

## Contributors

| Name | Responsibilities |
|---|---|
| **Shashank Gowda** | Embedded systems, sensor integration and IoT |
| **Dheeraj Bhaikar** | Dashboard software and backend integration of Adafruit IO |

## Usage Rights

This was developed as a paid project. All rights reserved. Contact the contributors before reusing or redistributing any part of it.