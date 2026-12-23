#pragma once

// When the title's next frame may start, so that its work reaches the card just in time (vk_low_latency.h), with no
// device and no clock of its own.
//
// A frame that starts as early as it can only waits longer: its work queues behind the frame before it, and the picture
// shows input that old. Held back until its work arrives just in time it shows the same picture at the same moment, with
// newer input. Three times per frame tell when that is, and one measure from the card:
//   start    its simulation started (the title reads the pad right after)
//   submit   its first work went to the card
//   finish   the card finished it
//   spare    how much later all of its work could have come without the card ever waiting for it; negative: how late it
//            came. Not only the first piece counts: the card runs a frame's first pieces faster than the title records
//            the next ones, so the recording must run ahead of the card, by several milliseconds.
// The head start a frame needed is then (finish of the frame before - start) - spare: the title's own time before the
// first submit, and the lead of the recording after it. The frames under way give the time the card gets free: each
// takes the card's time after the one before it, or after its own work came. The next frame may start the head start and
// a margin before that.
//
// The margin pays for what cannot be foreseen. A held frame whose work came late cost the frame rate that much, up to
// the time it was held (an earlier start would not have made up for more): the margin grows by a quarter of it, and
// shrinks a little with every frame that came in time, so holding costs about kLateGoalNs a frame whatever the scene does.
// Starting later also keeps the title's two threads from working on two frames at once for as long, and each gets
// faster for it. Measured on a card-bound flight (RTX 5070, 24 ms a frame), from the simulation's start to the real frame
// on the screen: 79 ms with the driver's sleep, 58 ms with a goal of 0.4 ms (0.2 ms a frame more idle card than with the
// driver, about 1 % of the frame rate), 63 ms with 0.2 ms, 58 ms with 0.7 ms (1.5 %).
//
// Nothing is held without a frame under way (nothing to queue behind), before enough of them are measured, or once the
// card is long overdue (a stall, or a frame the title dropped).

#include <algorithm>
#include <array>
#include <cstdint>

namespace host::gfx {

class FrameStartLaw {
  public:
    static constexpr int64_t kMarginFirstNs = 4'000'000, kMarginMostNs = 10'000'000;
    static constexpr int64_t kLateGoalNs = 400'000;      // what holding may cost a frame, on average
    static constexpr int64_t kUnknown = INT64_MAX;       // no spare time measured: the first submit's is taken
    static constexpr uint64_t kOverdueNs = 50'000'000;   // the card this late: hold nothing
    static constexpr uint32_t kSamples = 8, kEnough = 4; // the median's window, and what it needs to say anything

    // Frame ids rise; `held`: how long this law made it wait.
    void started(uint64_t id, uint64_t at, uint64_t held) noexcept {
        Frame& f = frames_[id % kFrames];
        f = {id, at, 0, int64_t(held)};
        newest_ = std::max(newest_, id);
    }
    void submits(uint64_t id, uint64_t at) noexcept {
        Frame& f = frames_[id % kFrames];
        if (f.id != id || f.submit)
            return;
        f.submit = at;
        lead_ = int64_t(at - f.start);
    }
    // Frames before it are finished too, or were dropped. Returns when it started (0: not known).
    uint64_t finished(uint64_t id, uint64_t at, int64_t spare = kUnknown) noexcept {
        if (id <= done_)
            return 0;
        const Frame& f = frames_[id % kFrames];
        if (f.id == id && f.submit && done_at_ != 0 && done_ + 1 == id) {
            const int64_t first = int64_t(done_at_) - int64_t(f.submit); // the first submit's own spare time
            const int64_t left = std::min(spare, first);
            ahead_.add(first - left);
            card_.add(int64_t(at) - int64_t(done_at_) + std::min<int64_t>(left, 0));
            if (f.held)
                margin_ = std::clamp<int64_t>(margin_ + (std::clamp<int64_t>(-left, 0, f.held) - kLateGoalNs) / 4, 0,
                                              kMarginMostNs);
        }
        done_ = id;
        done_at_ = at;
        return f.id == id ? f.start : 0;
    }

    // The earliest start for the next frame, as known at `now`; `now`: at once. Ask again after each submit and finish.
    uint64_t next_start(uint64_t now) const noexcept {
        if (card_.n < kEnough || newest_ <= done_ || newest_ - done_ >= kFrames)
            return now;
        const uint64_t ahead = uint64_t(ahead_.median());
        const uint64_t lead = uint64_t(lead_) + ahead; // lead_: the last frame's says more than older ones
        const uint64_t card = uint64_t(std::max<int64_t>(card_.median(), 0));
        uint64_t free = done_at_;
        for (uint64_t id = done_ + 1; id <= newest_; ++id) {
            const Frame& f = frames_[id % kFrames];
            if (f.id != id)
                continue; // dropped, or not seen
            free = std::max(free, f.submit ? f.submit + ahead : f.start + lead) + card;
            if (now > free) {
                if (now - free > kOverdueNs)
                    return now;
                free = now; // late: any moment now
            }
        }
        const uint64_t before = lead + uint64_t(margin_);
        return free > now + before ? free - before : now;
    }

    int64_t lead_ns() const noexcept { return lead_; }
    int64_t ahead_ns() const noexcept { return ahead_.median(); }
    int64_t card_ns() const noexcept { return card_.median(); }
    int64_t margin_ns() const noexcept { return margin_; }

  private:
    static constexpr uint32_t kFrames = 8; // more than the title ever has under way
    struct Frame {
        uint64_t id = 0, start = 0, submit = 0;
        int64_t held = 0;
    };
    struct Window {
        std::array<int64_t, kSamples> v{};
        uint32_t n = 0;
        void add(int64_t x) noexcept { v[n++ % kSamples] = x; }
        int64_t median() const noexcept {
            const uint32_t have = std::min(n, kSamples);
            if (!have)
                return 0;
            std::array<int64_t, kSamples> s = v;
            std::nth_element(s.begin(), s.begin() + have / 2, s.begin() + have);
            return s[have / 2];
        }
    };
    std::array<Frame, kFrames> frames_{};
    Window card_, ahead_; // the card's time for a frame; how far the recording must run ahead of the card
    int64_t lead_ = 0;    // from a frame's start to its first submit
    int64_t margin_ = kMarginFirstNs;
    uint64_t newest_ = 0, done_ = 0, done_at_ = 0;
};

} // namespace host::gfx
