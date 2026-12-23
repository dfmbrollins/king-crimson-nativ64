#pragma once

// Bounds the title's wait for NVIDIA Reflex's "start the next frame" (vkLatencySleepNV), with no device of its own.
//
// Reflex holds a frame's simulation back so that its work reaches the card just as the card is free: it shortens a queue.
// The driver sometimes keeps the signal back for long after that. The wait then ran to its 100 ms limit on every frame,
// and the game to 10 frames a second for seconds, with a card that had nothing to do. Once the card has had nothing to do
// for a moment, waiting on shortens no queue: the wait ends there. The title's threads work on two frames at once, and
// only frames started without a wait bring that back, so the next few are not held at all; more of them each time the
// driver does it again soon.

#include <algorithm>
#include <cstdint>

namespace host::gfx {

class ReflexSleepGuard {
  public:
    static constexpr uint64_t kSliceNs = 1'000'000; // how often the card is looked at while waiting
    static constexpr uint64_t kIdleNs = 2'000'000;  // idle for this long: nothing left to wait for
    static constexpr uint32_t kSkipFirst = 8;       // frames started without a wait after one was cut short
    static constexpr uint32_t kSkipMost = 256;
    static constexpr uint32_t kSettled = 120;       // waits that ended well before the next cut counts as the first

    // True: this frame starts without a wait.
    bool skip() noexcept {
        if (left_ == 0)
            return false;
        --left_;
        return true;
    }

    // Waits until `signaled(timeout_ns)` says so (true), the card has been idle for kIdleNs, or `limit_ns` has passed
    // (false: cut short). `idle()`: the card has finished everything it was given.
    template <class Signaled, class Idle, class Now>
    static bool wait(Signaled&& signaled, Idle&& idle, Now&& now, uint64_t limit_ns) {
        const uint64_t start = now();
        uint64_t idle_since = 0;
        for (;;) {
            if (signaled(std::min(kSliceNs, limit_ns)))
                return true;
            const uint64_t t = now();
            if (!idle())
                idle_since = 0;
            else if (idle_since == 0)
                idle_since = t;
            if (t - start >= limit_ns || (idle_since != 0 && t - idle_since >= kIdleNs))
                return false;
        }
    }

    // How a wait ended.
    void note(bool signaled) noexcept {
        if (signaled) {
            if (good_ < kSettled && ++good_ == kSettled)
                next_ = kSkipFirst;
            return;
        }
        good_ = 0;
        left_ = next_;
        next_ = std::min(next_ * 2, kSkipMost);
        ++cuts_;
    }

    uint64_t cuts() const noexcept { return cuts_; }

  private:
    uint32_t left_ = 0, next_ = kSkipFirst, good_ = 0;
    uint64_t cuts_ = 0;
};

} // namespace host::gfx
