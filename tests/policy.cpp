#include "policy.h"
#include <cassert>
#include <cstdio>

int main() {
    Policy p;
    assert(p.code(true, 0) == CloseFirst);
    p.door(false, 0);
    assert(p.code(true, 1) == Granted);
    p.door(true, 30000);
    p.door(true, 30001);
    assert(!p.alarm && !p.grant);
    p.door(false, 30002);
    p.door(true, 30003);
    assert(p.alarm && p.code(true, 30004) == CloseFirst);
    p.door(false, 30005);
    p.exitButton(30006);
    assert(p.alarm && !p.grant);
    assert(p.code(true, 30007) == Reset && !p.alarm && !p.grant);
    p.exitButton(31000);
    p.door(true, 31001);
    assert(!p.alarm);
    p.door(false, 32000);
    p.exitButton(33000);
    p.door(true, 63000);
    assert(p.alarm);
    Policy q;
    q.door(false, 0);
    assert(q.code(false, 0) == Denied);
    assert(q.code(false, 1) == Denied);
    assert(q.code(false, 2) == Locked);
    assert(q.code(true, 60001) == Locked);
    assert(q.code(true, 60002) == Granted);
    q.door(true, 90002);
    assert(q.alarm);
    Policy wrap;
    wrap.door(false, 0);
    wrap.code(true, UINT32_MAX - 999);
    wrap.tick(28999);
    assert(wrap.grant);
    wrap.tick(29000);
    assert(!wrap.grant);
    Policy startup;
    startup.exitButton(0);
    assert(!startup.grant);
    startup.door(true, 1);
    assert(startup.alarm);
    startup.door(false, 2);
    assert(startup.code(false, 3) == Denied);
    assert(startup.code(true, 4) == Reset);
    assert(startup.failures == 0);

    Policy blocked;
    blocked.door(false, UINT32_MAX - 10);
    for (int i = 0; i < 3; ++i) blocked.code(false, UINT32_MAX - 9);
    assert(blocked.code(true, 59989) == Locked);
    assert(blocked.code(true, 59990) == Granted);

    Sequence seq;
    seq.last = 7;
    seq.result = Denied;
    assert(!seq.fresh(7) && seq.previous(7) == Denied);
    assert(!seq.fresh(6) && seq.previous(6) == Stale && seq.fresh(8));
    puts("Policy and sequence checks passed");
}
