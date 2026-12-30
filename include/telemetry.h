#pragma once
#include <stdint.h>
#include <stdio.h>

// Shared with desktop tests. The hub owns one snapshot; MQTT receives copies.
struct Snapshot {
    int door = -1;
    bool active = false;
    uint32_t alerts = 0, moves = 0, shakes = 0, sounds = 0;
    void alarm(bool on) {
        if (on && !active) ++alerts;
        active = on;
    }
    void motion() { ++moves; }
    void shake() { ++shakes; }
    void sound() { ++sounds; }
};

enum Feed { Alert, Alarm, DoorState, Activity, FeedCount };
static const char* const feedNames[FeedCount] = {
    "security-alert", "security-alarm", "security-door", "security-motion"
};

struct Schedule {
    Snapshot sent;
    uint32_t lastSend = 0, beat = 0;
    bool started = false;
    unsigned pending = 0;
    void connected() {
        pending = (1u << FeedCount) - 2; // refresh values, never synthesize an alert
    }
    Feed next(const Snapshot& s, uint32_t now) const {
        if (started && uint32_t(now - lastSend) < 3000) return FeedCount;
        if (s.alerts != sent.alerts) return Alert;
        if (s.active != sent.active || (pending & (1u << Alarm))) return Alarm;
        if (s.door != sent.door || (pending & (1u << DoorState))) return DoorState;
        if ((pending & (1u << Activity)) || s.moves != sent.moves ||
            s.shakes != sent.shakes || s.sounds != sent.sounds ||
            uint32_t(now - beat) >= 60000) return Activity;
        return FeedCount;
    }
    void payload(char* out, size_t size, Feed f, const Snapshot& s, uint32_t now) const {
        if (f == Activity) {
            snprintf(out, size, "motion=%lu vibration=%lu sound=%lu uptime=%lus",
                     (unsigned long)s.moves, (unsigned long)s.shakes,
                     (unsigned long)s.sounds, (unsigned long)(now / 1000));
        } else {
            snprintf(out, size, "%d", f == Alert ? 1 : f == Alarm ? int(s.active) : s.door);
        }
    }
    void queued(Feed f, const Snapshot& s, uint32_t now) {
        started = true;
        lastSend = now;
        pending &= ~(1u << f);
        switch (f) {
            case Alert: sent.alerts = s.alerts; break;
            case Alarm: sent.active = s.active; break;
            case DoorState: sent.door = s.door; break;
            case Activity:
                sent.moves = s.moves;
                sent.shakes = s.shakes;
                sent.sounds = s.sounds;
                beat = now;
                break;
            default: break;
        }
    }
};
