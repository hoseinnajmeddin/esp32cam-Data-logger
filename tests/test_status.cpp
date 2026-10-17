#include "status_logic.h"
#include "logic.h"
#include <assert.h>
#include <stdio.h>
using indicators::Lights;
using indicators::Phase;
using indicators::State;
const indicators::Timing timing{5000,120000,500,125};
void expect(State &s, uint64_t now, Phase phase, bool blue) {
    Lights actual=s.sample(now);
    assert(actual.phase==phase && actual.blue==blue);
}
int main() {
    State s(timing);
    expect(s,0,Phase::Boot,true);
    expect(s,5000,Phase::Boot,true);
    s.ready();
    expect(s,5000,Phase::Ready,true);
    expect(s,5500,Phase::Ready,false);
    expect(s,6000,Phase::Ready,true);
    s.received(6000);
    expect(s,6000,Phase::AwaitingSave,true);
    s.syncedThrough(6000);
    expect(s,6100,Phase::Recording,true);
    expect(s,6225,Phase::Recording,false);
    expect(s,6350,Phase::Recording,true);
    assert(s.sample(10999).phase==Phase::Recording);
    expect(s,11000,Phase::Paused,true);
    expect(s,11199,Phase::Paused,true);
    expect(s,11200,Phase::Paused,true);
    expect(s,125999,Phase::Paused,true);
    expect(s,126000,Phase::Ready,true);
    expect(s,126500,Phase::Ready,false);
    // LED readiness at exactly 120s does not create a file/session.
    assert(!newSession(6000,126000,120000));
    assert(newSession(6000,126001,120000));

    // Resumption needs confirmation for NEW data, not a stale previous sync.
    s.received(130000);
    expect(s,130000,Phase::AwaitingSave,true);
    s.syncedThrough(6000);
    assert(s.sample(130020).phase==Phase::AwaitingSave);
    s.syncedThrough(130000);
    expect(s,130040,Phase::Recording,true);
    // Short inter-message gaps must keep the active state.
    s.received(134999);
    assert(s.sample(135000).phase==Phase::Recording);
    expect(s,139999,Phase::Paused,true);
    s.received(140010);
    expect(s,140010,Phase::AwaitingSave,true);
    s.syncedThrough(140010);
    expect(s,140020,Phase::Recording,true);

    // Repeated short/long pauses, including times past 32-bit millis rollover.
    uint64_t base=(1ULL<<32)+1000;
    for(int i=0;i<100;i++) {
        s.received(base);
        assert(s.sample(base).phase==Phase::AwaitingSave);
        s.syncedThrough(base);
        expect(s,base+1,Phase::Recording,true);
        expect(s,base+5000,Phase::Paused,true);
        expect(s,base+5200,Phase::Paused,true);
        if(i%2) expect(s,base+120000,Phase::Ready,true);
        base+=(i%2)?130000:10000;
    }
    s.fault();
    expect(s,base,Phase::Error,false);
    s.received(base); s.syncedThrough(base); s.ready();
    expect(s,base+200000,Phase::Error,false);
    State bootFailure(timing);
    bootFailure.fault();
    expect(bootFailure,0,Phase::Error,false);
    State warning(timing);
    warning.ready(); warning.received(1); warning.syncedThrough(1);
    warning.warning();
    expect(warning,2,Phase::Error,false);
    expect(warning,200000,Phase::Error,false);
    puts("PASS: boot, READY, confirmed writes, blink periods, steady pause, 120s boundary,");
    puts("      resumption, 100 pause cycles, 64-bit uptime, fatal/warning priority");
}
