#include "telemetry.h"
#include <cassert>
#include <cstdio>
#include <cstring>

int main() {
    Snapshot s;
    Schedule plan;
    plan.connected();
    char buf[96];
    plan.payload(buf, sizeof(buf), DoorState, s, 0);
    assert(!strcmp(buf, "-1"));
    for (int i = 0; i < 3; ++i) {
        uint32_t now = 3000 * i;
        Feed f = plan.next(s, now);
        assert(f == Feed(i + 1));
        plan.queued(f, s, now);
        assert(plan.next(s, now + 2999) == FeedCount);
    }
    assert(plan.next(s, 18000) == FeedCount);
    s.motion(); s.motion(); s.shake(); s.sound();
    s.door = 1;
    s.alarm(true);
    s.alarm(true);
    assert(s.alerts == 1);
    s.alarm(false);
    plan.connected();
    assert(plan.next(s, 18000) == Alert);
    plan.payload(buf, sizeof(buf), Alert, s, 18000);
    assert(!strcmp(buf, "1"));
    plan.queued(Alert, s, 18000);
    assert(plan.next(s, 21000) == Alarm);
    plan.payload(buf, sizeof(buf), Alarm, s, 21000);
    assert(!strcmp(buf, "0"));
    plan.queued(Alarm, s, 21000);
    assert(plan.next(s, 24000) == DoorState);
    plan.payload(buf, sizeof(buf), Activity, s, 24000);
    assert(!strcmp(buf, "motion=2 vibration=1 sound=1 uptime=24s"));
    assert(s.shakes == 1 && s.sounds == 1);
    plan.connected();
    assert(plan.next(s, 24000) == Alarm);
    plan.queued(Alarm, s, UINT32_MAX - 999);
    assert(plan.next(s, 1999) == FeedCount);
    assert(plan.next(s, 2000) == DoorState);
    Schedule busy;
    int published = 0;
    for (unsigned t = 0; t < 60000; ++t) {
        s.motion(); s.shake(); s.sound();
        Feed f = busy.next(s, t);
        if (f != FeedCount) {
            ++published;
            busy.queued(f, s, t);
        }
    }
    assert(published == 20);
    puts("Telemetry checks passed");
}
