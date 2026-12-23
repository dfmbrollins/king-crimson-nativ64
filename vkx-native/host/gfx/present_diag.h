#pragma once

// What a normal run log needs to tell a black screen apart from a black picture (issue #3: 4K fullscreen stayed black
// while 13,609 presents succeeded): the window SDL gave (driver, fullscreen, screen), each swapchain, the times vkx
// stops handing frames to the display, and a sparse sample of the picture it hands over. Pure helpers, no device.

#include <vulkan/vulkan.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace host::gfx {

// "fifo", "mailbox", "immediate", "fifo_relaxed", "fifo_latest_ready" or "other".
const char* present_mode_name(VkPresentModeKHR mode) noexcept;

// The SDL window flags a black screen can come from, comma-separated ("fullscreen,occluded"), or "none".
std::string window_flag_names(uint64_t sdl_window_flags);

// A name from SDL (a screen's) fit for a quoted log field: quotes become ', control characters ?, at most 64 bytes.
std::string quoted_field(const char* text);

// The frames vkx accepted but did not hand to the display, and why: a line when skipping starts, one when it ends.
enum class PresentSkip : uint8_t {
    none,
    hidden_window,  // SDL says hidden, minimized or occluded: the image is acquired and released, never presented
    untransferable, // the picture cannot be copied to the swapchain (format or colour space): recreate pending
    zero_surface,   // the surface reports a zero size (minimized on some systems): no swapchain image at all
};
const char* present_skip_name(PresentSkip why) noexcept;

// Spaces the frames of a frame generation burst, on the display worker. A burst is a real frame and the frames generated
// between it and the one before, generated ones first. The clock runs on when the first generated frame could be seen:
// handed to the display and finished by the card. Timed from when the CPU queued it, the card was a frame behind and the
// spacing had passed before there was a picture; bounded by the frame cap, it was too short for any game below its cap.
//
// The share is bounded by what a frame takes without this wait: the card's own busy time, or the frame cap's period. The
// interval between bursts alone would feed on itself. The next frame may start only once this one is shown, so a few slow
// frames made the wait longer, which made the next interval longer: the game ran at half speed for seconds, or at 10
// frames a second, until the interval passed kMaxNs.
class GeneratedFrameClock {
  public:
    // The burst's first generated frame can be seen since `shown`.
    void lead(uint64_t frame, uint32_t count, uint64_t shown) {
        if (count < 2 || count > 6) {
            *this = {};
            return;
        }
        const uint64_t elapsed = shown > shown_ ? shown - shown_ : 0;
        // No history at a start, after a missed burst, a mode change or a loading stall.
        if (shown_ && frame == frame_ + 1 && count == count_ && elapsed >= kMinNs && elapsed <= kMaxNs)
            history_[filled_++ % kHistory] = elapsed;
        else
            filled_ = 0;
        shown_ = shown;
        frame_ = frame;
        count_ = count;
    }
    // How long a later frame of that burst waits from `now`: its share of the interval after the first. 0 when late.
    // `unforced`: what a frame takes without the wait (unforced_ns); 0, unknown: nothing waits.
    uint64_t delay_ns(uint64_t frame, uint32_t index, uint32_t count, uint64_t now, uint64_t unforced) const {
        if (index == 1 || index >= count || frame != frame_ || count != count_ || !filled_ || now < shown_)
            return 0;
        // Generated indices are 1..N-1. Index zero is the real frame, last in the burst.
        const uint64_t target = std::min(interval_ns(), unforced) * (index ? index - 1 : count - 1) / count;
        const uint64_t elapsed = now - shown_;
        return target > elapsed ? target - elapsed : 0;
    }
    // What a frame takes without the wait, from the card's busy time a frame and the frame cap's period (0: none). The
    // eighth covers the gaps between the card's jobs.
    static uint64_t unforced_ns(uint64_t card_busy, uint64_t cap_period) {
        return std::max(card_busy + card_busy / 8, cap_period);
    }
    // The usual time between bursts: the median of the last few, so that one slow frame does not hold back the next.
    uint64_t interval_ns() const {
        const uint32_t n = filled_ < kHistory ? filled_ : kHistory;
        if (!n)
            return 0;
        std::array<uint64_t, kHistory> v = history_;
        std::sort(v.begin(), v.begin() + n);
        return v[(n - 1) / 2];
    }

  private:
    static constexpr uint32_t kHistory = 5;
    static constexpr uint64_t kMinNs = 4'000'000;   // 250 real frames a second
    static constexpr uint64_t kMaxNs = 100'000'000; // 10 a second: slower is a pause, not a cadence
    std::array<uint64_t, kHistory> history_{};
    uint64_t shown_ = 0, frame_ = 0;
    uint32_t filled_ = 0, count_ = 0;
};

class PresentSkipLog {
  public:
    struct Change {
        bool started = false;           // this present is the first skipped (for `reason`)
        bool ended = false;             // the run of skipped presents before this one ended
        PresentSkip reason = PresentSkip::none;
        PresentSkip ended_reason = PresentSkip::none;
        uint64_t ended_count = 0; // presents skipped in the run that ended
    };
    // One call per accepted present: none when it reached the display.
    Change note(PresentSkip why) noexcept;
    PresentSkip current() const noexcept { return current_; }
    uint64_t running() const noexcept { return count_; }

  private:
    PresentSkip current_ = PresentSkip::none;
    uint64_t count_ = 0;
};

// The picture sample: a grid of single texels copied from the composed picture (the present ring image) once in a
// while, then classified on the CPU when the display slot comes round again.
constexpr uint32_t kPictureSampleGrid = 8;
constexpr uint32_t kPictureSamples = kPictureSampleGrid * kPictureSampleGrid;
constexpr uint32_t kPictureSampleMaxTexelBytes = 8;
constexpr uint32_t kPictureSampleBytes = kPictureSamples * kPictureSampleMaxTexelBytes;
// Every this many accepted presents (about once a second at 60 fps), starting with the first.
constexpr uint64_t kPictureSampleEvery = 60;

inline bool picture_sample_due(uint64_t accepted_presents) noexcept {
    return accepted_presents > 0 && (accepted_presents - 1) % kPictureSampleEvery == 0;
}

// Bytes of one texel for the formats the sampler reads (0: not sampled).
uint32_t picture_sample_texel_bytes(VkFormat format) noexcept;

// The grid's copy regions into a buffer at `buffer_offset`, texels tightly packed in row-major order. Returns how many
// were written (kPictureSamples, or 0 for an empty image or a format the sampler does not read).
uint32_t picture_sample_regions(uint32_t width, uint32_t height, VkFormat format, VkDeviceSize buffer_offset,
                                VkBufferImageCopy (&out)[kPictureSamples]) noexcept;

struct PictureSample {
    bool read = false;     // the format was understood
    uint32_t lit = 0;      // samples whose colour channels are not all zero (alpha ignored)
    float max_value = 0;   // the largest colour channel seen: 0..1 for UNORM, linear value for FP16
    float mean_value = 0;  // the mean of each sample's largest channel
};
PictureSample classify_picture_sample(const void* texels, uint32_t count, VkFormat format) noexcept;

} // namespace host::gfx
