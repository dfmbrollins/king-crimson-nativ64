#pragma once
// In-run A/B toggle (perf-frametime): GFX_AB_TOGGLE=<frames> alternates phase A and phase B every <frames> frames
// (decided per recording from its frame number), so an experimental variant (split geometry today; any twin later)
// runs in phase B only and both phases see the same scene. Off (unset or 0): ab_phase_b() is always true, so a
// variant switched on by its own env runs everywhere as before. Each phase change is logged once:
//   "[gfx] ab toggle: phase B from frame N" / "phase A from frame N"
// so the analysis (bench/tools/g25ab.py) can assign GPU work to phases, leaving a margin around each switch.
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace host::gfx {

inline uint32_t ab_toggle_frames() noexcept {
    static const uint32_t n = [] {
        const char* e = std::getenv("GFX_AB_TOGGLE");
        const long v = e ? std::strtol(e, nullptr, 10) : 0;
        return v > 0 && v < 1000000 ? uint32_t(v) : 0u;
    }();
    return n;
}

inline bool ab_phase_b(uint64_t frame) noexcept {
    const uint32_t n = ab_toggle_frames();
    if (!n)
        return true;
    const bool b = ((frame / n) & 1u) != 0;
    static std::atomic<int64_t> logged_period{-1};
    const int64_t period = int64_t(frame / n);
    int64_t prev = logged_period.load(std::memory_order_relaxed);
    if (period > prev && logged_period.compare_exchange_strong(prev, period, std::memory_order_relaxed))
        std::fprintf(stderr, "[gfx] ab toggle: phase %c from frame %llu\n", b ? 'B' : 'A',
                     static_cast<unsigned long long>(uint64_t(period) * n));
    return b;
}

// GFX_WAIT_AB=1 (perf-frametime gate 56): the A/B toggle applies to the async-wait narrowing (phase B narrowed,
// phase A vkx's own rules), split geometry runs in both phases, and its phase-A prologues carry the profile tag 0x5916
// so the analysis still finds phase B by its 0x5917 spans (tools/g25ab.py).
inline bool wait_ab() noexcept {
    static const bool on = [] {
        const char* e = std::getenv("GFX_WAIT_AB");
        return e && *e == '1';
    }();
    return on;
}
// GFX_ARENA_AB=1 (perf-frametime gate 61): split geometry runs in both phases; phase A's zero-cut prologues take
// persistent slabs, phase B's the record arena; phase-A prologues are tagged 0x5916 as under GFX_WAIT_AB.
inline bool arena_ab() noexcept {
    static const bool on = [] {
        const char* e = std::getenv("GFX_ARENA_AB");
        return e && *e == '1';
    }();
    return on;
}
// GFX_AUTO_AB=1 (perf-frametime gate 63): split geometry in both phases; automatic twins in phase B only.
inline bool auto_ab() noexcept {
    static const bool on = [] {
        const char* e = std::getenv("GFX_AUTO_AB");
        return e && *e == '1';
    }();
    return on;
}
inline bool split_both_phases() noexcept { return wait_ab() || arena_ab() || auto_ab(); }
inline bool auto_twins_on(uint64_t frame) noexcept { return !auto_ab() || ab_phase_b(frame); }
inline bool split_phase_on(uint64_t frame) noexcept { return ab_phase_b(frame) || split_both_phases(); }

} // namespace host::gfx
