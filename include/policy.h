#pragma once
#include <stdint.h>

enum Event : uint8_t { Code, Open, Closed, Shake, Reply };
enum Result : uint8_t { Seen, Granted, Denied, Locked, CloseFirst, Reset, Stale };

struct Policy {
    bool alarm = false, open = false, known = false;
    bool grant = false;
    uint8_t failures = 0;
    uint32_t grantedAt = 0, lockedAt = 0;

    void tick(uint32_t now) {
        if (grant && now - grantedAt >= 30000) grant = false;
        if (failures >= 3 && now - lockedAt >= 60000) failures = 0;
    }

    void exitButton(uint32_t now) {
        if (!alarm && known && !open) {
            grant = true;
            grantedAt = now;
        }
    }

    Result code(bool valid, uint32_t now) {
        tick(now);
        if (failures >= 3) return Locked;
        if (!valid) {
            if (++failures == 3) {
                lockedAt = now;
                return Locked;
            }
            return Denied;
        }
        failures = 0;
        if (!known || open) return CloseFirst;
        if (alarm) {
            alarm = false;
            return Reset;
        }
        exitButton(now);
        return Granted;
    }

    void door(bool opened, uint32_t now) {
        tick(now);
        known = true;
        if (opened && !open) {
            if (!grant) alarm = true;
            grant = false;
        }
        open = opened;
    }
};

struct Sequence {
    uint64_t last = 0;
    Result result = Stale;
    bool fresh(uint64_t n) const { return n > last; }
    Result previous(uint64_t n) const { return n == last ? result : Stale; }
};
