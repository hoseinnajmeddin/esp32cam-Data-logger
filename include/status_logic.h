#pragma once
#include <stdint.h>

namespace indicators {
enum class Phase { Boot, Ready, AwaitingSave, Recording, Paused, Error };
struct Timing {
    uint64_t silenceMs, sessionGapMs, slowHalfMs, fastHalfMs;
};
struct Lights { bool blue; Phase phase; };

// Pure state machine. The hardware wrapper serializes all access across tasks.
class State {
public:
    explicit State(Timing timing) : timing_(timing) {}
    void ready() { ready_ = true; }
    void fault() { fault_ = true; }
    // Latch quality warnings (LED off) until reset; recording itself may continue.
    void warning() { warning_ = true; }
    void received(uint64_t ms) {
        if (!received_ || elapsed(ms, lastRx_) >= timing_.silenceMs)
            runStart_ = ms;
        lastRx_ = ms;
        received_ = true;
    }
    void syncedThrough(uint64_t rxMs) {
        lastSavedRx_ = rxMs;
        saved_ = true;
    }
    Lights sample(uint64_t now) {
        Phase next;
        if (fault_ || warning_) next = Phase::Error;
        else if (!ready_) next = Phase::Boot;
        else if (!received_ || elapsed(now, lastRx_) >= timing_.sessionGapMs)
            next = Phase::Ready;
        else if (elapsed(now, lastRx_) >= timing_.silenceMs)
            next = Phase::Paused;
        else if (saved_ && lastSavedRx_ >= runStart_)
            next = Phase::Recording;
        else next = Phase::AwaitingSave;

        if (next != phase_) { phase_ = next; entered_ = now; }
        const uint64_t age = elapsed(now, entered_);
        switch (phase_) {
        case Phase::Boot: return {true, phase_};
        case Phase::Error: return {false, phase_};
        case Phase::Paused: return {true, phase_};
        case Phase::Recording:
            return {(age / timing_.fastHalfMs) % 2 == 0, phase_};
        default:
            return {(age / timing_.slowHalfMs) % 2 == 0, phase_};
        }
    }
private:
    static uint64_t elapsed(uint64_t now, uint64_t then) {
        return now >= then ? now - then : 0;
    }
    Timing timing_;
    bool ready_ = false, fault_ = false, warning_ = false;
    bool received_ = false, saved_ = false;
    uint64_t lastRx_ = 0, runStart_ = 0, lastSavedRx_ = 0, entered_ = 0;
    Phase phase_ = Phase::Boot;
};
}
