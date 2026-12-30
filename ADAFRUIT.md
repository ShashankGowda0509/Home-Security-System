# Adafruit IO monitoring

The hub can publish four feeds to a private Adafruit IO account.
The alarm and password checks remain local. The hub subscribes to no commands.
Adafruit receives no images, passcodes or microphone recordings. Activity
patterns can reveal occupancy, so keep feeds and dashboards private.

## Enable on a provisioned hub

1. Replace any key shared in chat or source control through the key menu
   on [Adafruit IO](https://io.adafruit.com/). Update other devices using
   the old key. Keep the replacement off GitHub.
2. Complete [board provisioning](FIRMWARE.md#provisioning). Use a fixed
   2.4 GHz router channel matching all three nodes. Keep the router on a
   subnet other than the panel's 192.168.4.0/24.
3. On Adafruit IO, create any missing private feeds under the default group.
   Check their keys against the table below. Do not reuse public feeds.
4. Run `python configure_adafruit.py` from this repository in a terminal.
   The script uses the ignored local file `adafruit.local.json` if present. Otherwise enter the username and key at the prompts. On rotation, update the local file or move it outside the repository, then move the old generated header outside the repository and rerun the script.
   With vision disabled, enter the router credentials too. With vision enabled,
   the hub reuses the credentials in `include/vision_secrets.h`.
5. The script writes only `include/adafruit_secrets.h`, which Git ignores.
   It makes no network requests. Keep that file and the compiled binaries
   private. Run `python -m platformio run -e hub` and follow the
   [upload instructions](FIRMWARE.md#provisioning) for the hub only.
6. Watch the 115200 baud monitor for **Adafruit IO connected**. If no
   updates appear, check the router channel, internet access, clock sync,
   MQTT port 8883, account username, key and feed permissions.
   To disable, move the private Adafruit header outside the project and
   rebuild and flash the hub. Moving the file alone does not change a running board.

## Dashboard and alerts

The project account has a private **Home Security** dashboard. For another account, create these four display blocks.

| Feed key | Display | Meaning |
| --- | --- | --- |
| security-alert | Stream | A 1 indicates one or more new intrusions |
| security-alarm | Gauge | 1 sounding, 0 silent |
| security-door | Text | 1 open, 0 closed, -1 unknown or stale |
| security-motion | Stream | Combined motion, vibration and sound counts plus uptime in seconds |

The combined activity feed uses text such as `motion=2 vibration=1 sound=1 uptime=24s`.
Its counters reset at boot. It refreshes on changes and roughly once per minute while idle.
Use the latest activity timestamp to check whether the hub is reporting.

## Live laptop dashboard

Use the same Adafruit IO account as the hub. The Python process reads
`adafruit.local.json` from the repository root (fields `username` and `key`),
or uses `AIO_USERNAME` and `AIO_KEY` from the environment when that file is
absent. Keep the file private. The browser only receives selected feed data.
Other local users on the same computer can access the loopback monitor.

Install `paho-mqtt==2.1.0` and run `python dashboard.py`. Visit
[the local monitor](http://127.0.0.1:8766/) and enable sound in that tab.
The hub and laptop need internet access but can use different Wi-Fi networks.
MQTT over TLS delivers events. The browser keeps a local request open for
up to eight seconds. New records wake it immediately, including JPEGs.
HTTPS history refreshes on reconnect and periodically as a fallback.

- The laptop subscribes to the partner camera's private `intruder-photo`
  feed. Send a Base64 JPEG up to 1 MiB encoded. The dashboard keeps the
  three newest frames in server memory, newest first. Click a thumbnail
  to inspect it. A new capture automatically takes the main preview.
  Refreshing the page preserves the stack. Restarting the server restores
  only the frames Adafruit still has. Warnings and photos
  arrive independently. The display flags a photo older than the current
  camera warning. **Hide photo** hides it on screen without deleting it
  from Adafruit. Anyone with access to the local monitor can view the
  image, so run it only on a trusted computer.
- The laptop also listens to the partner board's `intruder-alert` feed.
  It displays text starting with WARNING, ALERT, INTRUDER or INTRUSION
  and accepts 1. Each new matching record can sound the laptop alert.
  MasterNode camera person and unauthorized door messages indicate that
  the hub activated its buzzer. A hub button silence, mode change, restart,
  timeout message or `security-alarm` zero silences alerts through that
  event. Later alerts can ring again. Acknowledge still works locally.
  The laptop never guesses a timeout because detection can extend it.
  Flash the updated MasterNode sketch for automatic timeout reporting
  (`Alarm timed out`). The existing button message works without reflashing.
  Confirmed person uploads now use the 15-second photo cooldown instead
  of the 60-second warning interval. This can increase photo traffic.
  The email notifier continues to watch only `security-alert`.
- Each new `security-alert` record with value `1` raises the banner, even when
  the last physical alarm state is silent. A new active `security-alarm` also
  raises it. Acknowledgment only silences the laptop. Repeated events can ring again.
- A standalone `security-alert` does not change the physical buzzer state.
  The hub reports that separately on `security-alarm`. Door values are
  0 closed, 1 open and -1 unknown. After 120 seconds without a valid activity
  heartbeat, displayed readings are marked as last known.
- The monitor uses the latest intrusion record. On opening, older events
  are shown as history. Keep the server and browser awake. Browser throttling,
  network outages and audio restrictions can delay or prevent warnings.
- Test without sending an intrusion using the labeled activity test below.
  Demo clicks never publish. Run `node tests/monitor.cjs` and
  `python -m unittest discover -s tests` for local checks.

## Email alerts

Choose one method to avoid duplicate emails. Neither method replaces the local alarm.

### Adafruit hosted Action

For email, if available on your account, add a reactive Action triggered
by **new data** on `security-alert` and select Email. Use the message
"HomeEntry detected an unauthorized opening. Check the current door and alarm
feeds." Use new data because consecutive events can both have value 1.
Check the [Adafruit email action guide](https://learn.adafruit.com/diy-iot-doorbell-camera-with-memento/enable-email-notifications).
Email can be delayed. Use the local buzzer as the primary alert.

### Python email notifier

If the hosted Action is unavailable, run one copy of `notify.py` on an
always-on computer with Python 3.10 or newer. It reads the private
`security-alert` feed over HTTPS. It never writes to the feed or changes
the alarm. Use your Adafruit IO username and key in environment variables
`AIO_USERNAME` and `AIO_KEY`, or reuse the ignored `adafruit.local.json`
file with fields `username` and `key`. The file takes precedence.

Run `python notify.py` to verify feed access without sending mail. Then
use the settings from your email provider. Example in PowerShell

```powershell
$env:HOMEENTRY_SMTP_HOST = "smtp.example.org"
$env:HOMEENTRY_SMTP_PORT = "465"
$env:HOMEENTRY_EMAIL = "your-address@example.org"
python notify.py --watch
```

Use port 465 for implicit TLS or 587 for STARTTLS. The prompt accepts the
provider's SMTP app password. Unattended deployments may supply it via
`HOMEENTRY_SMTP_PASSWORD` from a secret manager. The authenticated mailbox
is also the sole recipient. Never commit passwords or use your Adafruit
key as an email password.

The first run skips historical events. The notifier checks every 15 seconds,
groups new records with value 1 into one message and stores a local cursor.
It retries failures after 60 seconds. Keep the same cursor file across
restarts. Only the latest 100 retained records are checked. Long outages may
lose events, and a crash after mail submission can cause a duplicate.
Stop with Ctrl+C. Mail server acceptance does not confirm inbox delivery.

Run offline tests with `python -m unittest discover -s tests -p test_notify.py`.

## Check cloud access without a board

Install the desktop test dependency with `python -m pip install paho-mqtt==2.1.0`.
Run `python tests/cloud_check.py` for a read-only check of the four private feeds.
The tool reads the local credentials if present. Otherwise it prompts for the
username and key. It never reads credentials from the firmware binary.

To test the same MQTT port as the hub, run `python tests/cloud_check.py --publish-test`.
This writes one labeled simulated record to **security-motion** and verifies
it over HTTPS. The record remains in the activity stream. No alarm event is sent.
If port 8883 is blocked, `--websockets` tests the desktop client over port 443
instead. The ESP32 still needs port 8883.

## Verification and limits

- Confirm uptime advances before trusting a displayed state. An old feed
  value can remain visible after power or internet loss.
- With the door closed, authorize once and open it. No alert should arrive.
  Close and reopen without authorization. Check the buzzer, alert feed,
  alarm feed and email separately. Close and reset locally. The alarm
  feed should return to 0 without a second alert.
- Repeat with internet disconnected and the router still on. If the hub stays
  powered, an intrusion that starts and clears offline is flagged after
  reconnect. Multiple pending events can merge. Short door transitions
  may be missed by the dashboard. Counters reset at boot.
- MQTT uses the ESP32 certificate bundle, TLS and QoS 1. New messages are
  spaced at least three seconds apart. Other projects share the account
  quota. Retries can duplicate messages and delivery is not guaranteed.
  See the [Adafruit MQTT reference](https://io.adafruit.com/api/docs/mqtt).
- Test memory availability with the panel open during a camera request and
  an MQTT reconnect. Monitor radio behavior during Wi-Fi scans. The three
  ESP32 boards share a channel. Hardware testing is still required.
- Desktop checks use `g++ -std=c++11 -Iinclude tests/telemetry.cpp -o telemetry.exe`
  followed by `./telemetry.exe`. These tests need no cloud credentials.
