# Software plan

## Phone controls

The indoor hub serves a local web panel with a six-digit password, intrusion
alert and explicit alarm reset. A status poll updates the open page.
A reset request cannot grant entry even if the alarm changes in transit.
The existing Bluetooth route remains available.

## First working scenario

With the internet disconnected, enter a valid code, wait for the hub to
confirm, and open the door once without an alarm. Close and reopen it
without another code. The hub must sound the alarm immediately on receiving
the second opening. A camera failure must never delay this decision.

## Responsibilities

| Component | Inputs | Outputs |
| --- | --- | --- |
| Outside ESP32 | Phone over Bluetooth Classic serial, local button | LCD and phone feedback, entry request to hub |
| Door ESP32 | Debounced reed switch and vibration | Door state changes and vibration events |
| ESP32-CAM hub | Requests, door events, exit button, motion, sound | Decisions, acknowledgments, buzzer, optional vision evidence |

Keep the policy independent of board APIs so a desktop test can exercise
the same rules as the hub. Use encrypted ESP-NOW unicast with separate peer
keys. Only accept each event from its assigned peer. The hub validates the code so the outside board does not store it. A radio send alone
does not confirm entry. Require an application acknowledgment, bound phone retries, keep retrying queued door events,
and reject duplicate and stale requests. Keep credentials out of version control.

## Proposed behavior

- Start armed. A valid code grants one opening for 30 seconds from hub
  acceptance. At exactly 30 seconds the grant has expired.
- Three consecutive wrong codes block new attempts for 60 seconds.
  A successful attempt clears the failure count.
- The inside button grants one exit for 30 seconds. It cannot silence an alarm.
- Latch the alarm on an unauthorized opening. Require a valid code to reset
  after the door closes. Reset alone grants no entry.
- Treat motion, vibration, sound and person detection as evidence only.
  No sensor can grant access. Distinguish unavailable vision from no person.
- Report communication failures explicitly. A lost door event can prevent
  detection. Test radio loss and restarts before relying on the prototype.

## Implementation and verification order

1. Run deterministic desktop tests for authorization, expiry, repeated
   events, lockout, exit, reset and timer wraparound.
2. Build the three firmware targets. Test the protocol with duplicate,
   missing and out-of-order packets. Verify the LCD reflects the hub decision.
3. Test on the bench with mock credentials. Check startup with an open door,
   switch bounce, radio channel alignment, reboots, and loss of Wi-Fi.
   Resolve the conflicting buzzer wiring documents before connecting a load.
4. Add optional camera checks outside the alarm loop. Keep uploads disabled
   by default. Verify model availability, TLS, timeouts and invalid responses
   with test images before enabling any indoor captures.
5. Measure power and latency before enabling deep sleep. Repeat the first
   scenario after sleep and after power cycling each node.

The 60-second lockout, single-use grants, exit duration and reset procedure
are design proposals. The original README specifies three failed attempts
and a 30-second entry window.
