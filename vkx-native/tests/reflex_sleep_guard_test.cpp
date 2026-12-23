// ReflexSleepGuard against a driver and a card of its own clock: no device.
#include "gfx/reflex_sleep_guard.h"

#include <cstdio>

using host::gfx::ReflexSleepGuard;

namespace {
int g_failed = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++g_failed;
    }
}
constexpr uint64_t ms = 1'000'000;

// Waits for a signal at `signal`, on a card that is idle from `idle_from` to `idle_to`. Returns when the wait ended.
struct Wait {
    bool signaled;
    uint64_t at;
};
Wait wait(uint64_t signal, uint64_t idle_from, uint64_t idle_to, uint64_t limit = 100 * ms) {
    uint64_t t = 1000 * ms;
    const uint64_t zero = t;
    const bool s = ReflexSleepGuard::wait(
        [&](uint64_t timeout) {
            if (t - zero + timeout >= signal) {
                t = std::max(t, zero + signal);
                return true;
            }
            t += timeout;
            return false;
        },
        [&] { return t - zero >= idle_from && t - zero < idle_to; }, [&] { return t; }, limit);
    return {s, t - zero};
}
} // namespace

int main() {
    // As Reflex means it: the card is busy, and the signal ends the wait to the slice.
    Wait w = wait(9 * ms + 300'000, 1000 * ms, 1000 * ms);
    check(w.signaled && w.at == 9 * ms + 300'000, "a wait with a busy card ends at the signal");
    w = wait(0, 0, 1000 * ms);
    check(w.signaled && w.at == 0, "a signal already there ends it at once, on an idle card too");
    // The driver keeps the signal back: two milliseconds after the card has run out of work.
    w = wait(5000 * ms, 12 * ms, 5000 * ms);
    check(!w.signaled && w.at == 14 * ms, "an idle card ends it");
    // A gap between two of the card's jobs is no reason.
    w = wait(20 * ms, 5 * ms, 6 * ms);
    check(w.signaled && w.at == 20 * ms, "a short gap does not end it");
    w = wait(5000 * ms, 9000 * ms, 9000 * ms);
    check(!w.signaled && w.at == 100 * ms, "the limit ends it on a card that never idles");

    // What a cut leaves out: 8 frames, more each time it happens again soon, 256 at the most.
    ReflexSleepGuard g;
    auto skipped = [&] {
        uint32_t n = 0;
        while (g.skip()) ++n;
        return n;
    };
    check(skipped() == 0, "nothing is left out at first");
    g.note(true);
    check(skipped() == 0, "nor after a wait that ended well");
    uint32_t want = 8;
    for (int i = 0; i < 8; ++i) {
        g.note(false);
        check(skipped() == want, "8 frames, then twice as many each time");
        want = std::min(want * 2, 256u);
        for (int k = 0; k < 5; ++k) g.note(true);
    }
    for (int k = 0; k < 120; ++k) g.note(true);
    g.note(false);
    check(skipped() == 8, "8 again once it has gone well for a while");
    check(g.cuts() == 9, "cuts are counted");

    // Seven seconds without a signal, 24 ms of work a frame: the frames held up are few, and none by 100 ms.
    ReflexSleepGuard d;
    uint64_t t = 0, held = 0, worst = 0, frames = 0;
    while (t < 7000 * ms) {
        uint64_t wait_ms = 0;
        if (!d.skip()) {
            const Wait q = wait(9000 * ms, 0, 9000 * ms);
            d.note(q.signaled);
            wait_ms = q.at;
            ++held;
        }
        worst = std::max(worst, wait_ms);
        t += wait_ms + 24 * ms;
        ++frames;
    }
    check(held <= 6 && worst <= 4 * ms && frames >= 285, "a driver that stops signaling costs a few milliseconds");
    std::printf(g_failed ? "reflex_sleep_guard_test: %d failed\n" : "reflex_sleep_guard_test: ok\n", g_failed);
    return g_failed ? 1 : 0;
}
