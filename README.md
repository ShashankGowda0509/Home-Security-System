# Home Intruder Safety System

A three-node ESP32 system that treats a door opening as an intrusion unless a passcode was entered first. The hub adds camera, motion and sound checks to judge whether someone is inside without authorisation.

**Status:** wiring designed. Firmware not written yet. Hardware not yet validated.

## Architecture

```mermaid
flowchart LR
    U[Phone] -- Bluetooth passcode --> N1[Node 1: Outside door<br/>ESP32 + LCD + button]
    N1 -- ESP-NOW --> H[Node 3: Hub<br/>ESP32-CAM + PIR + sound + buzzer]
    N2[Node 2: Door<br/>ESP32 + reed + vibration] -- ESP-NOW --> H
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

## Planned logic

1. A correct passcode on Node 1 opens a 30 s entry window.
2. Door opens inside the window: authorised entry.
3. Door opens outside the window: intrusion, buzzer on.
4. Three wrong passcodes: temporary lockout.
5. Hub button: marks an exit, so leaving does not raise an alarm.
6. PIR, sound and camera raise the confidence that someone is present. The camera only answers "is a person visible?". Authorisation comes from the passcode state.

The 30 s window and sensor weighting are starting values to tune.

## Vision API

- Provider: Groq (`https://api.groq.com/openai/v1/chat/completions`)
- Model: `qwen/qwen3.8-27b` (check Groq's vision docs before coding, as models change)
- Capture interval: 30 to 60 s, to be decided. Motion-triggered capture is worth testing too.
- Keep the API key in an untracked `secrets.h`.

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
- [ ] ESP-NOW link between the three nodes
- [ ] Passcode entry and lockout
- [ ] Camera capture and Groq request
- [ ] Combined decision logic
