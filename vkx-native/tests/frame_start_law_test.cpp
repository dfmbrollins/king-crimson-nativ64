// When the title's next frame may start (gfx/frame_start_law.h), without a device: the arithmetic by hand, then closed
// loops with a model of the title's two threads and the card. A card-bound title: the queue in front of the card goes, at
// (nearly) the same frame rate. A processor-bound one is never held. A scene that gets heavier or lighter, a stall, a
// frame the title dropped, frames that never come back. A title whose recording must run ahead of the card.
#include "gfx/frame_start_law.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

using namespace host::gfx;

#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            std::fprintf(stderr, "FAIL %d %s\n", __LINE__, #x);                                                        \
            std::exit(1);                                                                                              \
        }                                                                                                              \
    } while (0)

namespace {

constexpr uint64_t kMs = 1'000'000;

void arithmetic() {
    FrameStartLaw law;
    uint64_t t = 1000 * kMs;
    CHECK(law.next_start(t) == t); // nothing under way
    // Frames 1 to 5: 10 ms of the title's time before the first work, 20 ms of the card's, back to back.
    uint64_t done = t;
    for (uint64_t id = 1; id <= 5; ++id) {
        const uint64_t submit = done - 5 * kMs, start = submit - 10 * kMs;
        law.started(id, start, 0);
        if (id <= 4)
            CHECK(law.next_start(start) == start); // too few measured
        law.submits(id, submit);
        done += 20 * kMs;
        law.finished(id, done);
    }
    CHECK(law.lead_ns() == int64_t(10 * kMs) && law.card_ns() >= int64_t(20 * kMs));
    CHECK(law.margin_ns() == FrameStartLaw::kMarginFirstNs); // none of them was held
    CHECK(law.next_start(done) == done);                     // all finished: the card has nothing to do
    // Frame 6 goes to the card as frame 5 ends. The next one's work is due 20 ms later.
    law.started(6, done - 10 * kMs, 5 * kMs);
    law.submits(6, done);
    const uint64_t want = done + 20 * kMs - 10 * kMs - uint64_t(law.margin_ns());
    CHECK(law.next_start(done) == want);
    CHECK(law.next_start(want - 1) == want);
    CHECK(law.next_start(want) == want);
    CHECK(law.next_start(want + kMs) == want + kMs); // late already: at once
    // Two under way: the second takes the card's time after the first, and a frame not submitted yet its lead time first.
    law.started(7, want, 5 * kMs);
    CHECK(law.next_start(want) == done + 40 * kMs - 10 * kMs - uint64_t(law.margin_ns()));
    // Frame 6 takes 5 ms longer: the next start moves with it.
    CHECK(law.next_start(done + 25 * kMs) == done + 25 * kMs + 20 * kMs - 10 * kMs - uint64_t(law.margin_ns()));
    // Far too long: nothing is held any more.
    const uint64_t stall = done + 20 * kMs + FrameStartLaw::kOverdueNs + 1;
    CHECK(law.next_start(stall) == stall);
    // Frame 6 never comes back (dropped): 7 finishing finishes it too.
    law.submits(7, done + 21 * kMs);
    law.finished(7, done + 60 * kMs);
    CHECK(law.next_start(done + 60 * kMs) == done + 60 * kMs);
    law.finished(6, done + 61 * kMs); // late news changes nothing
    CHECK(law.next_start(done + 62 * kMs) == done + 62 * kMs);
}

// The first submit came 9 ms early, but a later one had only 2 ms to spare: the recording must run 7 ms ahead.
void recording() {
    FrameStartLaw law;
    uint64_t done = 1000 * kMs;
    for (uint64_t id = 1; id <= 6; ++id) {
        const uint64_t submit = done - 9 * kMs;
        law.started(id, submit - 10 * kMs, 0);
        law.submits(id, submit);
        done += 30 * kMs;
        law.finished(id, done, 2 * int64_t(kMs));
    }
    CHECK(law.ahead_ns() == int64_t(7 * kMs) && law.lead_ns() == int64_t(10 * kMs));
    CHECK(law.card_ns() == int64_t(30 * kMs));
    law.started(7, done - 17 * kMs, 10 * kMs);
    law.submits(7, done - 7 * kMs);
    const int64_t margin = law.margin_ns();
    CHECK(law.next_start(done) == done + 30 * kMs - 17 * kMs - uint64_t(margin));
    // Its later work comes 4 ms late: that is not the card's time, and it widens the margin.
    law.finished(7, done + 34 * kMs, -4 * int64_t(kMs));
    CHECK(law.card_ns() == int64_t(30 * kMs));
    CHECK(law.margin_ns() == margin + int64_t(4 * kMs - FrameStartLaw::kLateGoalNs) / 4);
}

void margin() {
    // A held frame whose work comes 8 ms after the card is free: a quarter of what that cost is added.
    FrameStartLaw law;
    uint64_t done = 1000 * kMs;
    law.started(1, done - 20 * kMs, 0);
    law.submits(1, done - 10 * kMs);
    law.finished(1, done);
    law.started(2, done - 2 * kMs, 10 * kMs);
    law.submits(2, done + 8 * kMs);
    law.finished(2, done + 28 * kMs);
    CHECK(law.margin_ns() == FrameStartLaw::kMarginFirstNs + int64_t(8 * kMs - FrameStartLaw::kLateGoalNs) / 4);
    // The same from a frame that was not held says nothing about holding.
    law.started(3, done + 26 * kMs, 0);
    const int64_t before = law.margin_ns();
    law.submits(3, done + 36 * kMs);
    law.finished(3, done + 56 * kMs);
    CHECK(law.margin_ns() == before);
    // Held for 1 ms and 8 ms late: 7 of them were not the hold's.
    law.started(4, done + 54 * kMs, kMs);
    law.submits(4, done + 64 * kMs);
    law.finished(4, done + 84 * kMs);
    CHECK(law.margin_ns() == before + int64_t(kMs - FrameStartLaw::kLateGoalNs) / 4);
    // It never leaves its bounds.
    done += 84 * kMs;
    for (uint64_t id = 5; id < 2000; ++id) {
        const uint64_t gap = id < 1000 ? 30 * kMs : 0;
        law.started(id, done, 100 * kMs);
        law.submits(id, done + gap);
        done += gap + 10 * kMs;
        law.finished(id, done);
        CHECK(law.margin_ns() >= 0 && law.margin_ns() <= FrameStartLaw::kMarginMostNs);
        if (id == 999)
            CHECK(law.margin_ns() == FrameStartLaw::kMarginMostNs);
    }
    CHECK(law.margin_ns() == 0);
}

// The title: its main thread simulates (`before`), waits until its render thread is free, prepares the frame (`after`)
// and hands it over; the render thread records it, sending work to the card as it goes, then waits until the card has
// finished the frame before.
struct Title {
    double before = 10, after = 4, record = 15, card = 24, jitter = 0, ahead = 0;
};
struct Result {
    double fps = 0, delay = 0, delay_p90 = 0; // from a frame's start to the card finishing it
    uint32_t held = 0;
};
Result run(bool hold, const std::vector<Title>& frames, uint32_t from = 100) {
    std::mt19937 rng(7);
    std::normal_distribution<double> noise(0.0, 1.0);
    const size_t n = frames.size();
    const double base = 1000;
    std::vector<double> submit(n), done(n), spare(n);
    FrameStartLaw law;
    double main_free = base, render_free = base;
    size_t told_submit = 0, told_done = 0;
    std::vector<double> delay;
    Result r;
    const auto ns = [](double ms) { return uint64_t(ms * double(kMs)); };
    for (size_t i = 0; i < n; ++i) {
        const Title& f = frames[i];
        double t = main_free;
        const auto tell = [&] {
            for (; told_submit < i && submit[told_submit] <= t; ++told_submit)
                law.submits(told_submit + 1, ns(submit[told_submit]));
            for (; told_done < i && done[told_done] <= t; ++told_done)
                law.finished(told_done + 1, ns(done[told_done]), int64_t(spare[told_done] * double(kMs)));
        };
        const double asked = t;
        for (tell(); hold; tell()) {
            const double until = double(law.next_start(ns(t))) / double(kMs);
            if (until <= t + 1e-5)
                break;
            double next = until;
            if (told_submit < i)
                next = std::min(next, submit[told_submit]);
            if (told_done < i)
                next = std::min(next, done[told_done]);
            t = std::max(next, t + 1e-4);
        }
        r.held += t > asked && i >= from;
        law.started(i + 1, ns(t), ns(t - asked));
        const double wobble = f.jitter * noise(rng);
        submit[i] = std::max(t + std::max(1.0, f.before + wobble), render_free) + f.after;
        main_free = submit[i];
        const double recorded = submit[i] + f.record, before = i ? done[i - 1] : base;
        spare[i] = before - submit[i] - std::max(0.0, f.ahead + f.jitter * noise(rng));
        done[i] = std::max(before - std::min(spare[i], 0.0) + f.card + f.jitter * .5 * noise(rng), recorded + 2);
        render_free = std::max(recorded, before);
        if (i >= from)
            delay.push_back(done[i] - t);
    }
    std::sort(delay.begin(), delay.end());
    r.fps = 1000.0 * double(n - from) / (done[n - 1] - done[from - 1]);
    r.delay = delay[delay.size() / 2];
    r.delay_p90 = delay[delay.size() * 9 / 10];
    return r;
}

// What the frame rate may lose to holding, at `card` ms a frame: the goal, and a little for the way there.
double kept(double card) {
    return 1.0 - (double(FrameStartLaw::kLateGoalNs) / double(kMs) + 0.1) / card;
}

void closed_loops() {
    const std::vector<Title> steady(1000), noisy(3000, Title{.jitter = 2});
    const Result a0 = run(false, steady), a = run(true, steady);
    CHECK(a0.delay > 60 && a.delay < 45);   // the title's 14 ms, the card's 24, and the margin
    CHECK(a.fps > a0.fps * 0.999);
    const Result b0 = run(false, noisy), b = run(true, noisy);
    CHECK(b.delay < b0.delay - 18 && b.delay_p90 < b0.delay_p90 - 18);
    CHECK(b.fps > b0.fps * kept(24));
    // The card runs a frame's first pieces faster than the title records the next: 7 ms more of a head start.
    const std::vector<Title> ahead(3000, Title{.jitter = 1.5, .ahead = 7});
    const Result f0 = run(false, ahead), f = run(true, ahead);
    CHECK(f.fps > f0.fps * kept(24) && f.delay < f0.delay - 8);
    // The processor is the limit: the card waits for the title, nothing is ever held.
    const std::vector<Title> cpu(1000, Title{.before = 18, .after = 4, .record = 15, .card = 9, .jitter = 1});
    const Result c0 = run(false, cpu), c = run(true, cpu);
    CHECK(c.fps > c0.fps * 0.995);
    CHECK(c.delay <= c0.delay + 0.5);
    // The scene gets heavier, then lighter, at once.
    std::vector<Title> steps(1200, Title{.jitter = 1});
    for (size_t i = 400; i < 800; ++i)
        steps[i].card = 40;
    const Result d0 = run(false, steps), d = run(true, steps);
    CHECK(d.fps > d0.fps * kept(24) && d.delay < d0.delay - 15);
    // Now and then a frame takes the card or the title 80 ms: no lasting damage.
    std::vector<Title> hitches(3000, Title{.jitter = 1});
    for (size_t i = 150; i < hitches.size(); i += 97)
        (i & 1 ? hitches[i].card : hitches[i].before) = 80;
    const Result e0 = run(false, hitches), e = run(true, hitches);
    CHECK(e.fps > e0.fps * kept(24) && e.delay < e0.delay - 15);
}

} // namespace

int main() {
    arithmetic();
    recording();
    margin();
    closed_loops();
    std::puts("frame_start_law_test: ok");
}
