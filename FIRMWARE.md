# Build and bench guide

This prototype targets two original ESP32 DevKits and an AI Thinker ESP32-CAM.
Use a test code. Leave the buzzer disconnected until the hardware team verifies
the driver. The README and PDF disagree on the circuit. The software expects
an active-high control signal on GPIO12. Observe the hub's serial output first.

## Phone security panel

Open [the demo](web/index.html) directly in a browser before connecting any boards.
Choose **Test alarm**, enter **123456** and choose **Turn off alarm**.
Try opening the simulated door without authorization. Close it before resetting.
The test password works only in demo mode. Run `node tests/panel.cjs` for
automated checks of the page logic with simulated inputs.

After provisioning, connect one phone to **HomeEntry-Hub** using the generated
`panelPassword` from `include/secrets.h`. Stay connected even without internet.
Visit **http://192.168.4.1/** and verify the page says **Hub connected**.
Use your own six-digit entry code. The panel polls once a second while open.
It displays a red intrusion alert when the hub reports an active alarm.
The reset button requires a confirmed closed door and a valid code.
Resetting leaves the next opening protected. Both Bluetooth and Wi-Fi
share a three-attempt limit and 60-second lockout. A lost response means
the result is uncertain. Check the hub before submitting again.

The panel uses local HTTP without TLS. Keep the generated network password
private, use the dedicated hub network only, and do not expose the server
to the internet. Anyone joined to the network can read status. This is a
bench prototype. The panel itself does not send background notifications. Optional cloud monitoring is separate.
If using optional cloud vision, the router and panel must share a channel.
Check the radio and panel again when the router disconnects.

## Desktop

From this repository with Python 3 and a C++11 compiler available, run

```powershell
python -m pip install platformio
g++ -std=c++11 -Wall -Wextra -Iinclude tests/policy.cpp -o policy.exe
./policy.exe
python -m platformio run
```

The desktop C++ tests are optional for flashing. Use the Python interpreter from your PlatformIO environment for all build commands.

## Provisioning

1. Build without secrets first. Each target prints its station MAC at 115200
   baud and stops. This discovery image cannot operate the alarm.
2. Use the correct environment and serial port for each board. Example for
   the outside board on COM5, replacing both values as needed

   ```powershell
   python -m platformio device list
   python -m platformio run -e outside -t upload --upload-port COM5
   python -m platformio device monitor -p COM5 -b 115200
   ```

   Reset to read the MAC. Repeat with `door` and `hub`. Close the monitor
   before uploading again. The ESP32-CAM requires a serial programming adapter.
3. Run `python configure.py` in a terminal. Enter the three station MACs,
   the same fixed channel used by your router and a new 6–12 digit test code.
   The script creates an ignored `include/secrets.h` and refuses to overwrite
   it. Back it up privately. The code is embedded in the hub image.
4. Run `python -m platformio run -t clean` after adding or removing private headers. Build and flash all three environments again using that configuration.
   Keep firmware binaries private. Start the hub and then the door node with
   the door closed. Wait for "Door closed" on the hub monitor.
5. On a Bluetooth Classic capable phone use an SPP serial terminal, connect
   to **HomeEntry** and send the code followed by LF or CRLF. Wait for
   "Entry granted". The outside button redisplays the prompt. The LCD
   defaults to address 0x27. No standalone phone app is required.

## Bench acceptance tests

| Action | Expected outcome |
| --- | --- |
| Open before the hub receives any code | Alarm latches, including an open door on startup |
| Close after an alarm, submit correct code | Alarm resets, second code needed for entry |
| Submit correct code, open once, close, reopen | First opening allowed, second alarms |
| Wait at least 30 seconds after grant, open | Alarm |
| Send three incorrect codes and then a correct one | Locked until 60 seconds after the third failure |
| Press inside button with door closed, then leave | One permitted exit |
| Disconnect internet | Local alarm rules still apply on a shared radio channel |
| Interrupt the radio link, open and close, restore link | Confirm ordered replay and check delay |
| Reboot each node and repeat | Check counter continuity, alarm persistence and fresh door report |
| Trigger vibration, sound or motion alone | Serial evidence, no change to authorization |

## Optional remote monitoring

See [Adafruit IO setup](ADAFRUIT.md) for feed keys, dashboard blocks and email alerts. Camera processing is optional.

## Optional cloud vision

Leave disabled for local testing. Enabling this feature sends camera images
to Groq. Only test with permission and a non-private scene. Set
`ENABLE_VISION` to 1 in the generated configuration and create the ignored
`include/vision_secrets.h` using this structure

```cpp
#pragma once
constexpr char ssid[] = "YOUR_2_4_GHZ_SSID";
constexpr char wifiPassword[] = "YOUR_WIFI_PASSWORD";
constexpr char apiKey[] = "YOUR_GROQ_KEY";
constexpr char rootCA[] = R"PEM(-----BEGIN CERTIFICATE-----
REPLACE_WITH_TRUSTED_CA_PEM_FOR_API_GROQ_COM
-----END CERTIFICATE-----
)PEM";
```

Rebuild and upload the hub. The router must stay on the configured channel.
Allow time for network clock synchronization. Confirm the hub reports person,
no person, and unavailable responses separately. Check the
[Groq vision model documentation](https://console.groq.com/docs/vision)
before a live test. The camera task runs separately and cannot clear the alarm.

## Limits to test before deployment

- No dedicated Bluetooth pairing approval flow, secure boot, or flash
  encryption is configured. Protect board access, keys and serial terminal
  history. The code is entered over Bluetooth and forwarded over encrypted
  ESP-NOW. A nearby client could occupy the Bluetooth connection.
- A missing acknowledgment means the decision is uncertain. The hub may
  already have accepted the request. Its 30 s timer starts at acceptance.
- The door sends a status report every minute. After 90 seconds without a
  door report the hub invalidates pending entry and exit grants and logs a
  fault. It cannot detect a physical event until it receives a report.
- Door retries preserve order in RAM only. Queue overflow (16 waiting events)
  or power loss can lose events. Decisions use receipt time, so delayed
  openings can be misclassified. Avoid relying on this during outages.
- Counters are stored in flash. Erasing just one node can desynchronize
  counters. Reprovision all peers with new keys and synchronized clean
  storage if replacing hardware. Measure flash wear and battery life before
  longer use. A reboot during lockout restarts the full lockout.
- Test actual sensor polarity and sensitivity. Short digital pulses can be
  missed. The design assumes active-high motion, sound and vibration.
  The hub logs evidence without assigning a numerical confidence score.
- Remote alerts require a configured Adafruit IO Action. No independent power-loss alarm or automatic
  reconnection guarantee. This prototype requires physical validation.
