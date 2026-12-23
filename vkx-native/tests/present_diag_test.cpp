// The run-log diagnostics of a black screen (present_diag.h), without a device: names, the skipped-present runs, the
// picture sample's grid and its verdict for each format the ring can hold.
#include <SDL3/SDL_video.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "gfx/present_diag.h"
#include "gfx/perf_hud.h"
#include "gfx/vk_anti_lag.h"
#include <vector>
#include "gfx/vk_nvperf.h"

using namespace host::gfx;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}
bool near(float a, float b) { return std::fabs(a - b) < 1e-4f; }
} // namespace

int main() {
    check(std::string_view(sr_hud_label(5, 0)) == "XeSS pending", "pending XeSS is not an FSR fallback");
    check(std::string_view(sr_hud_label(6, 0)) == "Preset M pending", "pending preset M");
    check(std::string_view(sr_hud_label(4, 0)) == "FSR 4 pending", "pending FSR 4");
    check(std::string_view(sr_hud_label(5, 5)) == "XeSS", "active XeSS");
    check(std::string_view(sr_hud_label(6, 6)) == "Preset M", "active preset M");
    check(std::string_view(sr_hud_label(4, 4)) == "FSR 4", "active FSR 4");
    for (unsigned requested : {3, 4, 5, 6})
        check(std::string_view(sr_hud_label(requested, 3)) == "FSR 3.1", "actual FSR 3.1 dispatch");
    check(std::string_view(frame_gen_hud_label(true, false, false, false, true)) == "ANR FG", "ANR named");
    check(std::string_view(frame_gen_hud_label(false, true, false, false, true)) == "Radeon DLSS-G", "Radeon DLSS-G");
    check(std::string_view(frame_gen_hud_label(false, false, true, false, true)) == "Intel XeFG", "XeFG named");
    check(std::string_view(frame_gen_hud_label(false, false, false, true, true)) == "AMD FSR FG", "AMD FSR named");
    check(std::string_view(frame_gen_hud_label(false, false, false, false, true)) == "Motion", "Motion named");
    check(std::string_view(frame_gen_hud_label(false, false, false, false, false)) == "DLSS-G", "native DLSS-G");
    {
        char v[24];
        perf_hud_version("1.7.1+a7b3c9f", v);
        check(std::string_view(v) == "1.7.1+a7b3c9f", "version kept");
        perf_hud_version("1.7.1 $(x)\n/home", v);
        check(std::string_view(v) == "1.7.1xhome", "version only takes letters, digits, . + -");
        perf_hud_version(nullptr, v);
        check(v[0] == 0, "no version");
        perf_hud_version("0123456789012345678901234567", v);
        check(std::string_view(v).size() == 23, "version capped");
        PerfHud vh;
        PerfHudStats st;
        std::snprintf(st.adapter, sizeof st.adapter, "RTX 3090");
        std::snprintf(st.driver, sizeof st.driver, "620.73.04");
        perf_hud_version("1.7.1", st.version);
        vh.frame(1, st);
        vh.frame(400'000'000, st);
        vh.build(PerfHudLevel::Frame, 1920, 1080);
        check(vh.footer().rfind("V1.7.1 \xc2\xb7 RTX 3090", 0) == 0, "footer starts with the version");
        check(vh.card_row().empty(), "no GPU row below the Full level");
        check(!vh.build(PerfHudLevel::Full, 1920, 1080).empty(), "Full fits 1080p with the GPU row");
        check(vh.footer() == "V1.7.1", "Full footer: the version (the card has its own row)");
        check(vh.card_row() == "RTX 3090 \xc2\xb7 Driver 620.73.04", "GPU row names the card and the NVIDIA driver");
        check(!vh.build(PerfHudLevel::Full, 1280, 720).empty(), "Full fits 720p with the GPU row");
        // Mesa's driver text names itself (a name too long for one row puts the driver on its own).
        std::snprintf(st.adapter, sizeof st.adapter, "RX 9070 XT (RADV GFX1201)");
        std::snprintf(st.driver, sizeof st.driver, "Mesa 26.2.0-arch1.1");
        vh.frame(800'000'000, st);
        vh.build(PerfHudLevel::Full, 1920, 1080);
        check(vh.card_row() == "RX 9070 XT (RADV GFX1201) \xc2\xb7 Mesa 26.2.0-arch1.1", "GPU row with Mesa");
        st.driver[0] = 0;
        vh.frame(1'200'000'000, st);
        vh.build(PerfHudLevel::Full, 1920, 1080);
        check(vh.card_row() == "RX 9070 XT (RADV GFX1201)", "GPU row without a driver");
        vh.build(PerfHudLevel::Fps, 1920, 1080);
        check(vh.footer().empty(), "no footer at the FPS level");
    }
    PerfHud hud;
    hud.frame(1, {});
    // The background's quads come first: the glass, then its edge (PerfHud::background; perf_hud_test.cpp has the
    // layouts' own checks).
    for (auto level : {PerfHudLevel::Fps, PerfHudLevel::Bar, PerfHudLevel::Frame, PerfHudLevel::Full}) {
        auto panel = hud.build(level, 1920, 1080);
        const auto bg = hud.background();
        const size_t content = bg.fill + bg.outline + bg.line;
        check(bg.fill >= 1 && panel.size() > content && panel[0].a == 230, "default overlay unchanged");
        if (panel.size() <= content) continue;
        if (bg.outline) check(panel[bg.fill].a == 30, "default overlay edge");
        const auto text_alpha = panel[content].a;
        for (auto [percent, alpha] : {std::pair{0, 255}, {50, 128}, {100, 0}, {10, 230}}) {
            auto q = hud.build(level, 1920, 1080, PerfHudCorner::TopLeft, percent);
            check(q[0].a == alpha && q[content].a == text_alpha, "only the panel changes on cached layouts");
            if (percent == 100) check(q[bg.fill].a == 0 && q[content - 1].a == 0, "transparent border");
        }
    }
    for (auto height : {720u, 1080u, 2160u}) {
        std::string rows = "Single player";
        for (int i = 0; i < 25; ++i) rows += i == 7 ? "\n>Selected" : "\nItem";
        auto panel = hud.menu(rows, height * 16 / 9, height);
        check(panel.size() > 100, "host menu visible without the performance overlay");
        bool highlight = false;
        for (const auto& q : panel) {
            highlight |= q.u == PerfHudQuad::kSolid && q.b == 122;
            check(q.x >= 0 && q.y >= 0 && q.x + q.w <= int(height * 16 / 9) && q.y + q.h <= int(height),
                  "menu inside picture");
        }
        check(highlight, "selected menu row highlighted");
        check(hud.menu({}, 1280, 720).empty(), "closing host menu clears quads");
    }
    static std::vector<uint64_t> marks;
    AntiLag lag;
    lag.input(1);
    check(!lag.claim(), "unavailable Anti-Lag is inert");
    lag.attach(VK_NULL_HANDLE, [](VkDevice, const VkAntiLagDataAMD* data) {
        const auto* p = data->pPresentationInfo;
        marks.push_back(p ? 2 * p->frameIndex + (p->stage == VK_ANTI_LAG_STAGE_PRESENT_AMD) : 0);
    });
    lag.input(30); lag.input(30); lag.input(31); lag.render(30);
    const auto first = lag.claim();
    check(first == 1 && lag.claim() == 0, "claim once at real PresentX");
    lag.render(31); lag.present(first); lag.present(first); lag.present(lag.claim());
    lag.input(32); lag.render(32); (void)lag.claim(); // dropped before scanout
    lag.input(33); lag.render(33); lag.present(lag.claim()); lag.shutdown();
    check(marks == std::vector<uint64_t>{2, 4, 3, 5, 6, 8, 9, 0}, "Anti-Lag pairs input with real frames only");
    // Frame spacing at 2x through 6x. No wall clock in these tests.
    for (uint32_t count = 2; count <= 6; ++count) {
        constexpr uint64_t step = 36'000'000, start = 100'000'000;
        GeneratedFrameClock clock;
        clock.lead(4, count, start);
        check(!clock.delay_ns(4, 0, count, start, step), "the first burst is not spaced");
        clock.lead(5, count, start + step);
        check(!clock.delay_ns(5, 1, count, start + step, step), "the first generated frame never waits");
        for (uint32_t k = 1; k < count; ++k)
            check(clock.delay_ns(5, (k + 1) % count, count, start + step + 1000, step) == step * k / count - 1000,
                  "even shares of the interval, less what has passed");
        check(!clock.delay_ns(5, 0, count, start + 2 * step, step), "never wait when late");
        check(!clock.delay_ns(6, 0, count, start + step, step), "another burst's frame does not wait");
        check(!clock.delay_ns(5, 0, count == 6 ? 2 : count + 1, start + step, step), "nor one of another mode");
        clock.lead(6, count, start + step + 500'000'000);
        check(!clock.delay_ns(6, 0, count, start + step + 500'000'000, step), "a loading stall is not a cadence");
        clock.lead(7, 0, start + 700'000'000);
        check(!clock.interval_ns() && !clock.delay_ns(7, 0, 0, start + 700'000'000, step), "a frame without a burst clears it");
    }
    // One slow frame: the next keep the usual spacing, and the interval follows a lasting change within three bursts.
    {
        GeneratedFrameClock clock;
        uint64_t at = 100'000'000, frame = 1;
        auto burst = [&](uint64_t ms) { at += ms * 1'000'000; clock.lead(frame++, 2, at); return clock.delay_ns(frame - 1, 0, 2, at, 24'000'000) / 1'000'000; };
        burst(0);
        for (int i = 0; i < 6; ++i) check(burst(24) == 12, "24 ms bursts: 12 ms each");
        check(burst(60) == 12, "a 60 ms frame does not hold back its real one for 30");
        check(burst(24) == 12 && burst(24) == 12, "nor the ones after it");
        burst(16), burst(16);
        check(burst(16) == 8, "a faster game is followed by the third burst");
        // Below a 60 fps cap the share is the game's own interval, not the cap's.
        for (int i = 0; i < 3; ++i) burst(24);
        check(burst(24) == 12, "a game below its cap");
        frame += 1;
        check(burst(24) == 0, "a missed burst starts over");
    }
    // The wait never feeds on itself. A game whose next frame starts only once the last is shown, with a card that needs
    // 22 ms: after slow frames of any length the wait stays under what the card's own time allows, and so do the frames.
    // By the interval alone, the same game would settle at twice its frame time.
    for (const uint64_t slow : {47u, 64u, 95u}) {
        constexpr uint64_t ms = 1'000'000, card = 22 * ms;
        const uint64_t unforced = GeneratedFrameClock::unforced_ns(card, 16'666'667);
        check(unforced == card * 9 / 8, "the card's time and an eighth");
        for (const bool bounded : {true, false}) {
            GeneratedFrameClock clock;
            uint64_t at = 100 * ms, frame = 1;
            for (int i = 0; i < 6; ++i) clock.lead(frame++, 2, at += slow * ms);
            uint64_t took = 0;
            for (int i = 0; i < 40; ++i) {
                const uint64_t wait = clock.delay_ns(frame - 1, 0, 2, at, bounded ? unforced : UINT64_MAX);
                took = wait + 24 * ms; // shown, and only then the next frame's 24 ms
                clock.lead(frame++, 2, at += took);
            }
            check(bounded ? took <= 37 * ms : took >= 47 * ms, bounded ? "the frame time stays near its own" : "what the bound prevents");
        }
    }
    check(GeneratedFrameClock::unforced_ns(5'000'000, 16'666'667) == 16'666'667, "a light frame follows the cap");
    {
        GeneratedFrameClock clock;
        clock.lead(1, 2, 100'000'000), clock.lead(2, 2, 124'000'000);
        check(clock.delay_ns(2, 0, 2, 124'000'000, 0) == 0, "nothing waits while the card's time is unknown");
    }
    NvPerfRangeNames names;
    NvPerfRangeMeta meta;
    meta.range_name = names.next(50, 40);
    check(meta.range_name == "p40#0" && names.next(51, 40) == meta.range_name &&
          names.next(50, 40) == "p40#1" && names.next(51, 11) == "p11#0", "stable per-pass profiling names");
    check(format_nvperf_range_meta_row(2, 50, 0, meta).starts_with("2\t50\tp40#0\t0\t"), "matching range metadata");
    // Names.
    check(std::strcmp(present_mode_name(VK_PRESENT_MODE_FIFO_KHR), "fifo") == 0, "fifo");
    check(std::strcmp(present_mode_name(VK_PRESENT_MODE_MAILBOX_KHR), "mailbox") == 0, "mailbox");
    check(std::strcmp(present_mode_name(VK_PRESENT_MODE_IMMEDIATE_KHR), "immediate") == 0, "immediate");
    check(std::strcmp(present_mode_name(VK_PRESENT_MODE_FIFO_LATEST_READY_KHR), "fifo_latest_ready") == 0,
          "fifo_latest_ready");
    check(std::strcmp(present_mode_name(VkPresentModeKHR(0x7fff)), "other") == 0, "unknown mode");
    check(window_flag_names(0) == "none", "no flags");
    check(window_flag_names(SDL_WINDOW_FULLSCREEN | SDL_WINDOW_OCCLUDED | SDL_WINDOW_VULKAN) == "fullscreen,occluded",
          "fullscreen and occluded, other flags left out");
    check(window_flag_names(SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_INPUT_FOCUS) ==
              "hidden,minimized,focus",
          "hidden, minimized, focus");

    // Screen names go in quoted fields: X11's carry a quote of their own.
    check(quoted_field("Virtual-0 169093200\"") == "Virtual-0 169093200'", "a quote in the name");
    check(quoted_field("DP-1\n\t") == "DP-1??", "control characters");
    check(quoted_field(nullptr).empty(), "no name");
    check(quoted_field(std::string(100, 'x').c_str()).size() == 64, "at most 64 bytes");

    // Skipped presents: one line where a run starts, one where it ends with its length.
    {
        PresentSkipLog log;
        PresentSkipLog::Change c = log.note(PresentSkip::none);
        check(!c.started && !c.ended, "presented frames say nothing");
        c = log.note(PresentSkip::hidden_window);
        check(c.started && !c.ended && c.reason == PresentSkip::hidden_window, "a hidden window starts a run");
        for (int i = 0; i < 4; ++i) {
            c = log.note(PresentSkip::hidden_window);
            check(!c.started && !c.ended, "a run in progress says nothing");
        }
        check(log.running() == 5 && log.current() == PresentSkip::hidden_window, "five frames skipped so far");
        c = log.note(PresentSkip::untransferable);
        check(c.ended && c.ended_reason == PresentSkip::hidden_window && c.ended_count == 5 && c.started &&
                  c.reason == PresentSkip::untransferable,
              "another reason ends the run and starts its own");
        c = log.note(PresentSkip::none);
        check(c.ended && !c.started && c.ended_reason == PresentSkip::untransferable && c.ended_count == 1,
              "a presented frame ends the run");
        c = log.note(PresentSkip::zero_surface);
        check(c.started && std::strcmp(present_skip_name(c.reason), "zero_surface") == 0, "zero surface");
    }

    // The sample schedule: the first accepted frame, then one in every kPictureSampleEvery.
    check(!picture_sample_due(0), "nothing before the first frame");
    check(picture_sample_due(1), "the first frame");
    check(!picture_sample_due(2) && !picture_sample_due(kPictureSampleEvery), "not in between");
    check(picture_sample_due(kPictureSampleEvery + 1) && picture_sample_due(2 * kPictureSampleEvery + 1),
          "then every kPictureSampleEvery");

    // The grid: cell centres, tightly packed texels, inside the image whatever its size.
    {
        VkBufferImageCopy r[kPictureSamples];
        check(picture_sample_regions(3840, 2160, VK_FORMAT_R8G8B8A8_UNORM, 512, r) == kPictureSamples, "64 regions");
        check(r[0].imageOffset.x == 240 && r[0].imageOffset.y == 135, "first cell centre at 4K");
        check(r[kPictureSamples - 1].imageOffset.x == 3600 && r[kPictureSamples - 1].imageOffset.y == 2025,
              "last cell centre at 4K");
        check(r[0].bufferOffset == 512 && r[1].bufferOffset == 516 && r[63].bufferOffset == 512 + 63 * 4,
              "texels packed from the slot's offset");
        bool one_texel = true;
        for (const auto& x : r)
            one_texel &= x.imageExtent.width == 1 && x.imageExtent.height == 1 && x.imageExtent.depth == 1 &&
                         x.bufferRowLength == 0 && x.imageSubresource.aspectMask == VK_IMAGE_ASPECT_COLOR_BIT;
        check(one_texel, "single-texel regions of the colour aspect");
        check(picture_sample_regions(1, 1, VK_FORMAT_B8G8R8A8_UNORM, 0, r) == kPictureSamples &&
                  r[63].imageOffset.x == 0 && r[63].imageOffset.y == 0,
              "a 1x1 image samples its only texel");
        check(picture_sample_regions(3, 2, VK_FORMAT_R16G16B16A16_SFLOAT, 0, r) == kPictureSamples &&
                  r[63].imageOffset.x <= 2 && r[63].imageOffset.y <= 1 && r[1].bufferOffset == 8,
              "a small FP16 image stays inside and packs 8-byte texels");
        check(picture_sample_regions(0, 2160, VK_FORMAT_R8G8B8A8_UNORM, 0, r) == 0, "an empty image is not sampled");
        check(picture_sample_regions(64, 64, VK_FORMAT_D32_SFLOAT, 0, r) == 0, "a format it cannot read");
        check(kPictureSampleBytes >= kPictureSamples * picture_sample_texel_bytes(VK_FORMAT_R16G16B16A16_SFLOAT),
              "the slot holds the widest texels");
    }

    // The verdict: colour only, alpha ignored, for every format the ring holds.
    {
        uint8_t rgba[kPictureSamples * 4];
        for (uint32_t i = 0; i < kPictureSamples; ++i) {
            rgba[4 * i + 0] = rgba[4 * i + 1] = rgba[4 * i + 2] = 0;
            rgba[4 * i + 3] = 255;
        }
        PictureSample s = classify_picture_sample(rgba, kPictureSamples, VK_FORMAT_R8G8B8A8_UNORM);
        check(s.read && s.lit == 0 && s.max_value == 0.0f, "opaque black is black");
        rgba[4 * 5 + 2] = 255; // one texel's blue (red in BGRA)
        rgba[4 * 9 + 0] = 51;
        s = classify_picture_sample(rgba, kPictureSamples, VK_FORMAT_B8G8R8A8_SRGB);
        check(s.lit == 2 && near(s.max_value, 1.0f) && near(s.mean_value, (1.0f + 0.2f) / 64), "two lit texels");

        uint32_t a2[kPictureSamples];
        for (auto& v : a2)
            v = 0xc0000000u; // alpha only
        s = classify_picture_sample(a2, kPictureSamples, VK_FORMAT_A2B10G10R10_UNORM_PACK32);
        check(s.read && s.lit == 0, "10-bit alpha alone is black");
        a2[0] |= 0x3ffu << 20;
        s = classify_picture_sample(a2, kPictureSamples, VK_FORMAT_A2R10G10B10_UNORM_PACK32);
        check(s.lit == 1 && near(s.max_value, 1.0f), "a 10-bit channel at full scale");

        uint16_t h[kPictureSamples * 4] = {};
        for (uint32_t i = 0; i < kPictureSamples; ++i)
            h[4 * i + 3] = 0x3c00; // alpha 1.0
        h[0] = 0x8000;             // -0
        h[4] = 0xbc00;             // -1: no light
        h[9] = 0x7e00;             // NaN: no light
        s = classify_picture_sample(h, kPictureSamples, VK_FORMAT_R16G16B16A16_SFLOAT);
        check(s.read && s.lit == 0, "FP16 alpha, negative, -0 and NaN are black");
        h[8] = 0x4400; // 4.0 (HDR above white)
        h[13] = 0x0001; // the smallest subnormal
        s = classify_picture_sample(h, kPictureSamples, VK_FORMAT_R16G16B16A16_SFLOAT);
        check(s.lit == 2 && near(s.max_value, 4.0f), "FP16 values above 1 and subnormals are lit");

        check(!classify_picture_sample(rgba, kPictureSamples, VK_FORMAT_D32_SFLOAT).read, "unknown format");
        check(!classify_picture_sample(nullptr, kPictureSamples, VK_FORMAT_R8G8B8A8_UNORM).read, "no data");
    }

    if (failures)
        return 1;
    std::puts("present_diag_test: ok");
    return 0;
}
