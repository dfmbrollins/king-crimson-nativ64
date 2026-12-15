// The C ABI's performance HUD (0.19): the shared port's HUD feed (app/src/perf_hud_feed.cpp) without its mod overlay.
// The level and corner come from vkx_start, F9 on vkx's window steps the level (off, fps, frame, full, off), and the HUD
// is drawn on the presented picture only, never in a frame the game reads back. With it, at any level, a one-line
// notice while the driver compiles pipelines (the full level names them in its panel instead).
#include "vkx.h"
#include "vkx_hud.h"

#include "diag/timeline.h"
#include "gfx/d3d12_xs.h"
#include "gfx/perf_hud.h"
#include "gfx/vk_backend.h"
#include "os/self.h"
#include "runlog.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <memory>
#include <string>

#include <dlfcn.h>

namespace {

namespace tl = diag::tl;
using host::gfx::PerfHud;
using host::gfx::PerfHudLevel;
using host::gfx::PerfHudStats;

std::atomic<uint8_t> g_level{uint8_t(PerfHudLevel::Off)};
std::atomic<uint8_t> g_corner{uint8_t(host::gfx::PerfHudCorner::TopLeft)};
std::atomic<std::shared_ptr<const std::string>> g_menu;
std::atomic<bool> g_menu_visible{false};
std::atomic<uint64_t> g_drawn{0}; // presents the HUD put quads on
std::atomic<bool> g_notice_on{true};
std::atomic<uint32_t> g_transparency{10};
std::atomic<uint64_t> g_notice_presents{0};
std::atomic<uint32_t> g_compiling{0};
constexpr uint64_t kNoticeLingerNs = 2'000'000'000ull; // the notice stays this long after the last compile

// The presenting thread's: whether the driver is compiling, as the notice shows it.
struct Compiles {
    uint64_t last_finished = 0, base = 0, active_ns = 0;
    bool seen = false, showing = false;
    uint32_t in_flight = 0;
    uint64_t done = 0; // finished since the notice came up

    void look(uint64_t now) {
        uint64_t finished = 0;
        vkx_pipeline_compiles(&in_flight, &finished);
        const bool moved = in_flight > 0 || (seen && finished != last_finished);
        if (moved) {
            if (!showing)
                base = seen ? last_finished : finished;
            showing = true;
            active_ns = now;
        } else if (showing && now - active_ns >= kNoticeLingerNs) {
            showing = false;
        }
        last_finished = finished;
        seen = true;
        done = finished - base;
    }
};

// Where the frame goes, from the ledger's rows written since the last look (diag/timeline.h LedgerTotals). vkx opens
// no run folder, so the ledger has no rows and these stay unknown unless a host opens one.
struct LedgerMeans {
    tl::LedgerTotals last;
    bool have_last = false;
    uint32_t sim = 0, render_record = 0, gpu_busy = 0;
    float game_ms = -1, render_ms = -1, submit_ms = -1, gpu_ms = -1, pacing_ms = -1;

    void look() {
        tl::LedgerTotals now;
        if (!tl::ledger_totals(&now))
            return;
        if (!sim)
            sim = tl::ledger_column_id("g_sim_us");
        if (!render_record)
            render_record = tl::ledger_column_id("g_render_record_us");
        if (!gpu_busy)
            gpu_busy = tl::ledger_column_id("gpu_busy_us");
        if (have_last && now.rows > last.rows) {
            const double rows = double(now.rows - last.rows);
            auto column_ms = [&](uint32_t id, float before) {
                const uint64_t n = id ? now.col_rows[id] - last.col_rows[id] : 0;
                return n ? float(double(now.col[id] - last.col[id]) / double(n) * 1e-3) : before;
            };
            auto bucket_ms = [&](tl::Bucket b) {
                return float(double(now.bucket_ns[size_t(b)] - last.bucket_ns[size_t(b)]) / rows * 1e-6);
            };
            game_ms = column_ms(sim, game_ms);
            render_ms = column_ms(render_record, render_ms);
            gpu_ms = column_ms(gpu_busy, gpu_ms);
            submit_ms = bucket_ms(tl::Bucket::close) + bucket_ms(tl::Bucket::submit) + bucket_ms(tl::Bucket::flush);
            pacing_ms = bucket_ms(tl::Bucket::pacing);
        }
        if (!have_last || now.rows > last.rows) {
            last = now;
            have_last = true;
        }
    }
};

// The presenting thread's: the HUD, and what it reads less often than every frame.
struct Feed {
    PerfHud hud;
    LedgerMeans ledger;
    uint64_t detail_ns = 0, ram_ns = 0;
    uint64_t ram_bytes = 0, pipelines = PerfHudStats::kUnknown, pipelines_built = PerfHudStats::kUnknown;
};

uint64_t now_ns() {
    return uint64_t(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}


// ================================================================== King Crimson: F9 overlay and F10 settings menu
// The overlay's system figures come from a background thread that samples only while the overlay shows (4 Hz):
// /proc/stat (CPU), /proc/meminfo (RAM), NVML through dlopen (GPU use, video memory, board power). The frame rates
// come from the presenting thread's own clock at each rendered frame (allocation-free rings).
namespace kc {

std::atomic<bool> g_overlay{false};
std::atomic<bool> g_menu_open{false};

struct NvmlUtil { unsigned int gpu, memory; };
struct NvmlMem { unsigned long long total, free, used; };
union NvmlValue { double d; unsigned int ui; unsigned long ul; unsigned long long ull; long long sll; };
struct NvmlFieldValue {
    unsigned int field_id, scope_id;
    long long timestamp, latency_us;
    int value_type, ret;
    NvmlValue value;
};
constexpr unsigned kFieldPowerInstant = 186; // NVML_FI_DEV_POWER_INSTANT (milliwatts)

struct Nvml {
    void* lib = nullptr;
    void* dev = nullptr;
    int (*init)() = nullptr;
    int (*by_index)(unsigned, void**) = nullptr;
    int (*util)(void*, NvmlUtil*) = nullptr;
    int (*mem)(void*, NvmlMem*) = nullptr;
    int (*power)(void*, unsigned*) = nullptr;
    int (*fields)(void*, int, NvmlFieldValue*) = nullptr;
    bool tried = false, ok = false;
    void open() {
        tried = true;
        lib = dlopen("libnvidia-ml.so.1", RTLD_NOW | RTLD_LOCAL);
        if (!lib)
            return;
        init = reinterpret_cast<int (*)()>(dlsym(lib, "nvmlInit_v2"));
        by_index = reinterpret_cast<int (*)(unsigned, void**)>(dlsym(lib, "nvmlDeviceGetHandleByIndex_v2"));
        util = reinterpret_cast<int (*)(void*, NvmlUtil*)>(dlsym(lib, "nvmlDeviceGetUtilizationRates"));
        mem = reinterpret_cast<int (*)(void*, NvmlMem*)>(dlsym(lib, "nvmlDeviceGetMemoryInfo"));
        power = reinterpret_cast<int (*)(void*, unsigned*)>(dlsym(lib, "nvmlDeviceGetPowerUsage"));
        fields = reinterpret_cast<int (*)(void*, int, NvmlFieldValue*)>(dlsym(lib, "nvmlDeviceGetFieldValues"));
        ok = init && by_index && init() == 0 && by_index(0, &dev) == 0 && dev;
    }
};

struct SysFigures {
    float cpu_pct = -1, gpu_pct = -1, power_w = -1;
    double ram_used_gb = -1, ram_total_gb = -1, vram_used_gb = -1, vram_total_gb = -1;
};

class Sampler {
  public:
    void want(bool on) {
        {
            std::lock_guard<std::mutex> lk(mu_);
            want_ = on;
            if (on && !thread_.joinable())
                thread_ = std::thread([this] { run(); });
        }
        cv_.notify_all();
    }
    SysFigures figures() {
        std::lock_guard<std::mutex> lk(mu_);
        return fig_;
    }

  private:
    void run() {
        Nvml nvml;
        uint64_t last_busy = 0, last_total = 0;
        for (;;) {
            {
                std::unique_lock<std::mutex> lk(mu_);
                cv_.wait(lk, [&] { return want_; });
            }
            SysFigures f;
            if (FILE* st = std::fopen("/proc/stat", "r")) {
                unsigned long long v[8]{};
                if (std::fscanf(st, "cpu %llu %llu %llu %llu %llu %llu %llu %llu", &v[0], &v[1], &v[2], &v[3], &v[4],
                                &v[5], &v[6], &v[7]) == 8) {
                    const uint64_t total = v[0] + v[1] + v[2] + v[3] + v[4] + v[5] + v[6] + v[7];
                    const uint64_t busy = total - v[3] - v[4];
                    if (last_total && total > last_total)
                        f.cpu_pct = float(100.0 * double(busy - last_busy) / double(total - last_total));
                    last_busy = busy;
                    last_total = total;
                }
                std::fclose(st);
            }
            if (FILE* mi = std::fopen("/proc/meminfo", "r")) {
                char key[64];
                unsigned long long kb = 0, total = 0, avail = 0;
                while (std::fscanf(mi, "%63s %llu kB\n", key, &kb) == 2) {
                    if (!std::strcmp(key, "MemTotal:"))
                        total = kb;
                    else if (!std::strcmp(key, "MemAvailable:"))
                        avail = kb;
                }
                std::fclose(mi);
                if (total) {
                    f.ram_total_gb = double(total) / (1024.0 * 1024.0);
                    f.ram_used_gb = double(total - avail) / (1024.0 * 1024.0);
                }
            }
            if (!nvml.tried)
                nvml.open();
            if (nvml.ok) {
                NvmlUtil u{};
                if (nvml.util && nvml.util(nvml.dev, &u) == 0)
                    f.gpu_pct = float(u.gpu);
                NvmlMem m{};
                if (nvml.mem && nvml.mem(nvml.dev, &m) == 0 && m.total) {
                    f.vram_used_gb = double(m.used) / double(1ull << 30);
                    f.vram_total_gb = double(m.total) / double(1ull << 30);
                }
                NvmlFieldValue fv{};
                fv.field_id = kFieldPowerInstant;
                if (nvml.fields && nvml.fields(nvml.dev, 1, &fv) == 0 && fv.ret == 0 && fv.value.ui > 0) {
                    f.power_w = float(fv.value.ui) / 1000.0f;
                } else {
                    unsigned mw = 0;
                    if (nvml.power && nvml.power(nvml.dev, &mw) == 0)
                        f.power_w = float(mw) / 1000.0f;
                }
            }
            {
                std::unique_lock<std::mutex> lk(mu_);
                if (f.cpu_pct < 0)
                    f.cpu_pct = fig_.cpu_pct;
                fig_ = f;
                cv_.wait_for(lk, std::chrono::milliseconds(250), [&] { return !want_; });
            }
        }
    }
    std::mutex mu_;
    std::condition_variable cv_;
    bool want_ = false;
    SysFigures fig_;
    std::thread thread_; // lives for the process (detached at exit with it)
};

Sampler& sampler() {
    static Sampler* s = new Sampler; // never destroyed: its thread may still wait at exit
    return *s;
}

// The presenting thread's frame clock: rendered frames and the pictures shown, over 250 ms refreshes, and the last
// 1000 rendered frame times for the 1% low.
struct Rates {
    static constexpr size_t kN = 1000;
    std::array<uint32_t, kN> ring{};
    std::array<uint32_t, kN> scratch{};
    size_t head = 0, count = 0;
    uint64_t last_frame = ~0ull, last_ns = 0, window_ns = 0;
    uint32_t rendered = 0, shown = 0;
    float native_fps = 0, shown_fps = 0, low_fps = 0;
    void reset() { *this = Rates{}; }
    void frame(uint64_t frame_no, uint64_t now, uint32_t presented) {
        if (frame_no == last_frame)
            return;
        last_frame = frame_no;
        if (last_ns) {
            const uint64_t d = std::min<uint64_t>(now - last_ns, 4'000'000'000ull);
            ring[head] = uint32_t(d);
            head = (head + 1) % kN;
            count = std::min(count + 1, kN);
        } else {
            window_ns = now;
        }
        last_ns = now;
        ++rendered;
        shown += std::max<uint32_t>(1, presented);
        if (now - window_ns >= 250'000'000ull) {
            const double secs = double(now - window_ns) * 1e-9;
            native_fps = float(double(rendered) / secs);
            shown_fps = float(double(shown) / secs);
            rendered = shown = 0;
            window_ns = now;
            if (count >= 10) {
                std::copy(ring.begin(), ring.begin() + count, scratch.begin());
                const size_t k = std::min(count - 1, size_t(double(count) * 0.99));
                std::nth_element(scratch.begin(), scratch.begin() + k, scratch.begin() + count);
                low_fps = scratch[k] ? float(1e9 / double(scratch[k])) : 0;
            }
        }
    }
};

// ---- the settings menu
struct Option {
    const char* label;
    const char* value; // what the config file stores
};
struct Item {
    const char* name;
    const char* key; // the config key (the launcher's setting)
    std::vector<Option> options;
    int at = 0, launched = 0;
    bool live = false; // takes effect now (else at the next launch)
};
struct Menu {
    std::vector<Item> items;
    int sel = 0;
    bool dirty = false;
    std::string status;
    bool ready = false;
};
Menu g_menu_state; // the window thread changes it, the presenting thread reads it: guarded by g_menu_mu
std::mutex g_menu_mu;
host::gfx::VkDeviceContext* g_dev = nullptr;

int match(const std::vector<Option>& opts, const char* v, int fallback) {
    if (!v)
        return fallback;
    std::string s(v);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\n'))
        s.pop_back();
    for (size_t i = 0; i < opts.size(); ++i)
        if (s == opts[i].value)
            return int(i);
    if (!s.empty() && (s[0] == '0' || s[0] == '.' || (s[0] >= '1' && s[0] <= '9'))) { // a scale: the nearest mode
        const double f = std::atof(s.c_str());
        int best = fallback;
        double bd = 1e9;
        for (size_t i = 0; i < opts.size(); ++i) {
            const double d = std::abs(std::atof(opts[i].value) - f);
            if (opts[i].value[0] && d < bd) {
                bd = d;
                best = int(i);
            }
        }
        return best;
    }
    return fallback;
}

void menu_init_locked() {
    Menu& m = g_menu_state;
    if (m.ready)
        return;
    m.ready = true;
    m.items = {
        {"DLSS mode", "LARP_UPSCALER_SCALE",
         {{"DLAA (native)", "1"}, {"Quality", "0.6666667"}, {"Balanced", "0.58"}, {"Performance", "0.5"},
          {"Ultra performance", "0.3333333"}}},
        {"DLSS model preset", "LARP_DLSS_PRESET",
         {{"Default", ""}, {"Preset J", "J"}, {"Preset K", "K"}, {"Preset L", "L"}, {"Preset M", "M"}}},
        {"Ray reconstruction", "NATIV64_VKX_DLSS_RR", {{"On", "on"}, {"Off", "off"}}},
        {"Frame generation", "NATIV64_VKX_DLSS_FG", {{"Off", "off"}, {"2x", "2x"}, {"3x", "3x"}, {"4x", "4x"}}},
        {"Performance overlay (F9)", "NATIV64_VKX_HUD", {{"Off", "off"}, {"On", "full"}}},
    };
    m.items[0].at = match(m.items[0].options, std::getenv("LARP_UPSCALER_SCALE"), 0);
    m.items[1].at = match(m.items[1].options, std::getenv("LARP_DLSS_PRESET"), 0);
    m.items[2].at = match(m.items[2].options, std::getenv("NATIV64_VKX_DLSS_RR"), 1);
    m.items[3].at = match(m.items[3].options, std::getenv("NATIV64_VKX_DLSS_FG"), 0);
    m.items[4].at = g_overlay.load() ? 1 : 0;
    for (Item& it : m.items)
        it.launched = it.at;
    m.items[4].live = true;
    // frame generation switches live between off and the mode it was started with (its resources exist)
    m.items[3].live = g_dev && g_dev->dlss_fg_running();
}

// The config file the launcher reads at its next start (KING_CRIMSON_CONFIG: its folder): KEY=VALUE lines.
bool save_locked(std::string& why) {
    const char* dir = std::getenv("KING_CRIMSON_CONFIG");
    if (!dir || !*dir) {
        why = "no config folder (start King Crimson from its launcher)";
        return false;
    }
    const std::string path = std::string(dir) + "/ingame.conf", tmp = path + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "w");
    if (!f) {
        why = "cannot write " + path;
        return false;
    }
    std::fprintf(f, "# King Crimson: written by the in-game menu (F10); the launcher takes these at its start\n");
    for (const Item& it : g_menu_state.items)
        std::fprintf(f, "%s=%s\n", it.key, it.options[size_t(it.at)].value);
    const bool ok = std::fflush(f) == 0;
    std::fclose(f);
    if (!ok || std::rename(tmp.c_str(), path.c_str()) != 0) {
        why = "cannot write " + path;
        return false;
    }
    return true;
}

void apply_live_locked(const Item& it) {
    if (!std::strcmp(it.key, "NATIV64_VKX_HUD")) {
        g_overlay.store(it.at == 1, std::memory_order_release);
        sampler().want(it.at == 1);
    } else if (!std::strcmp(it.key, "NATIV64_VKX_DLSS_FG") && g_dev && it.live) {
        // live: off pauses generation, the launched mode resumes it; any other mode waits for the next launch
        g_dev->set_fg_user_paused(it.at == 0);
    }
}

void close_menu_locked() {
    Menu& m = g_menu_state;
    if (m.dirty) {
        std::string why;
        m.status = save_locked(why) ? "Saved" : why;
        m.dirty = false;
    }
    g_menu_open.store(false, std::memory_order_release);
    host::app::runlog_line(false, "King Crimson: settings menu closed (%s)", m.status.c_str());
}

} // namespace kc
} // namespace

extern "C" void vkx_set_menu_text(const char* text, uint32_t bytes) {
    if (text && bytes && bytes <= 4096) {
        g_menu.store(std::make_shared<const std::string>(text, bytes), std::memory_order_release);
        g_menu_visible.store(true, std::memory_order_release);
    } else {
        g_menu_visible.store(false, std::memory_order_release);
        g_menu.store(nullptr, std::memory_order_release);
    }
}

namespace vkx {

void hud_configure(uint32_t level, uint32_t corner, bool compile_notice, uint32_t transparency) {
    vkx_set_menu_text(nullptr, 0);
    g_transparency.store(transparency, std::memory_order_release);
    g_notice_on.store(compile_notice, std::memory_order_release);
    g_level.store(uint8_t(level <= VKX_HUD_FULL ? level : VKX_HUD_OFF), std::memory_order_release);
    g_corner.store(uint8_t(corner <= VKX_HUD_BOTTOM_RIGHT ? corner : VKX_HUD_TOP_LEFT), std::memory_order_release);
    // King Crimson: any level the launcher asks for starts the F9 overlay shown
    kc::g_overlay.store(level != VKX_HUD_OFF && level <= VKX_HUD_FULL, std::memory_order_release);
    if (kc::g_overlay.load(std::memory_order_acquire))
        kc::sampler().want(true);
}

void hud_next_level() {
    uint8_t level = g_level.load(std::memory_order_acquire);
    while (!g_level.compare_exchange_weak(level, uint8_t(host::gfx::next_perf_hud_level(PerfHudLevel(level))),
                                          std::memory_order_acq_rel)) {
    }
    host::app::runlog_line(false, "vkx: performance overlay %s (F9)",
                           host::gfx::perf_hud_level_name(PerfHudLevel(g_level.load(std::memory_order_acquire))));
}

void hud_attach(host::gfx::VkDeviceContext& dev) {
    kc::g_dev = &dev;
    dev.set_present_hud([&dev](const host::gfx::VkDeviceContext::PresentHudPicture& picture) {
        static PerfHud* overlay_hud = nullptr; // the presenting thread's only; a hidden overlay keeps nothing
        static PerfHud* menu_hud = nullptr;
        static PerfHud* notice_hud = nullptr; // the compile notice's own
        static kc::Rates* rates = nullptr;
        static Compiles compiles;
        static std::vector<host::gfx::PerfHudQuad> combined;
        static std::vector<host::gfx::HudRow> rows;
        const bool overlay = kc::g_overlay.load(std::memory_order_acquire);
        const bool menu = kc::g_menu_open.load(std::memory_order_acquire);
        const auto corner = host::gfx::PerfHudCorner(g_corner.load(std::memory_order_acquire));
        const uint64_t now = now_ns();
        compiles.look(now);
        g_compiling.store(compiles.in_flight, std::memory_order_relaxed);
        auto notice = [&](int offset) -> std::span<const host::gfx::PerfHudQuad> {
            if (!g_notice_on.load(std::memory_order_acquire) || !compiles.showing) {
                delete notice_hud;
                notice_hud = nullptr;
                return {};
            }
            if (!notice_hud)
                notice_hud = new PerfHud;
            char line[96];
            std::snprintf(line, sizeof line, "Building shaders: %u in progress, %llu done", compiles.in_flight,
                          (unsigned long long)compiles.done);
            auto q = notice_hud->notice(line, picture.width, picture.height, corner, offset);
            if (!q.empty())
                g_notice_presents.fetch_add(1, std::memory_order_relaxed);
            return q;
        };
        // A host menu (upstream's, e.g. F8 cheats) is independent of the overlay: it takes the layer while shown.
        if (g_menu_visible.load(std::memory_order_acquire)) {
            if (auto host_menu = g_menu.load(std::memory_order_acquire)) {
                static PerfHud host_menu_hud;
                auto q = host_menu_hud.menu(*host_menu, picture.width, picture.height);
                return host::gfx::VkDeviceContext::PresentHud{q, &host_menu_hud.atlas()};
            }
        }
        if (!overlay && !menu) {
            delete overlay_hud;
            overlay_hud = nullptr;
            delete menu_hud;
            menu_hud = nullptr;
            delete rates;
            rates = nullptr;
            const auto q = notice(0);
            if (q.empty())
                return host::gfx::VkDeviceContext::PresentHud{};
            return host::gfx::VkDeviceContext::PresentHud{q, &notice_hud->atlas()};
        }
        combined.clear();
        const host::gfx::HudAtlas* atlas = nullptr;
        int below = 0;
        char buf[64];
        if (overlay) {
            if (!overlay_hud)
                overlay_hud = new PerfHud;
            if (!rates)
                rates = new kc::Rates;
            PerfHudStats stats;
            dev.perf_hud_stats(stats, false);
            rates->frame(picture.frame, now, stats.presented);
            const kc::SysFigures f = kc::sampler().figures();
            rows.clear();
            auto row = [&](const char* name, const char* value) { rows.push_back({name, value, 0}); };
            auto known = [](double v) { return v >= 0; };
            std::snprintf(buf, sizeof buf, known(f.cpu_pct) ? "%.0f %%" : "-", double(f.cpu_pct));
            row("CPU usage", buf);
            std::snprintf(buf, sizeof buf, known(f.ram_used_gb) ? "%.1f / %.1f GB" : "-", f.ram_used_gb,
                          f.ram_total_gb);
            row("RAM", buf);
            std::snprintf(buf, sizeof buf, known(f.gpu_pct) ? "%.0f %%" : "-", double(f.gpu_pct));
            row("GPU usage", buf);
            std::snprintf(buf, sizeof buf, known(f.vram_used_gb) ? "%.1f / %.1f GB" : "-", f.vram_used_gb,
                          f.vram_total_gb);
            row("VRAM", buf);
            std::snprintf(buf, sizeof buf, known(f.power_w) ? "%.0f W" : "-", double(f.power_w));
            row("GPU power", buf);
            std::snprintf(buf, sizeof buf, "%.1f", double(rates->native_fps));
            row("Native FPS", buf);
            std::snprintf(buf, sizeof buf, "%.1f", double(rates->shown_fps));
            row("Frame gen FPS", buf);
            std::snprintf(buf, sizeof buf, rates->low_fps > 0 ? "%.1f" : "-", double(rates->low_fps));
            row("1% low FPS", buf);
            const auto q = overlay_hud->panel("KING CRIMSON", rows, picture.width, picture.height, corner);
            combined.insert(combined.end(), q.begin(), q.end());
            atlas = &overlay_hud->atlas();
            if (!q.empty())
                below = int(q[0].h) + int(std::max<uint32_t>(4, picture.height / 135));
        } else {
            delete overlay_hud;
            overlay_hud = nullptr;
            delete rates;
            rates = nullptr;
        }
        if (const auto q = notice(below); !q.empty()) {
            combined.insert(combined.end(), q.begin(), q.end());
            atlas = &notice_hud->atlas();
        }
        if (menu) {
            if (!menu_hud)
                menu_hud = new PerfHud;
            rows.clear();
            bool any_later = false;
            {
                std::lock_guard<std::mutex> lk(kc::g_menu_mu);
                kc::menu_init_locked();
                const kc::Menu& m = kc::g_menu_state;
                for (size_t i = 0; i < m.items.size(); ++i) {
                    const kc::Item& it = m.items[i];
                    const bool later = it.at != it.launched && !it.live;
                    any_later |= later;
                    std::string v = std::string("<  ") + it.options[size_t(it.at)].label + "  >" + (later ? " *" : "");
                    rows.push_back({it.name, v, uint8_t(int(i) == m.sel ? 1 : later ? 3 : 0)});
                }
                rows.push_back({"Up / Down: choose    Left / Right: change", "", 2});
                rows.push_back({"Enter: save    Esc or F10: close", "", 2});
                if (any_later)
                    rows.push_back({"* takes effect at the next launch", "", 2});
                if (!m.status.empty())
                    rows.push_back({m.status, "", 2});
            }
            const auto q = menu_hud->panel("KING CRIMSON - SETTINGS", rows, picture.width, picture.height, corner,
                                           /*centred=*/true);
            combined.insert(combined.end(), q.begin(), q.end());
            atlas = &menu_hud->atlas();
        } else {
            delete menu_hud;
            menu_hud = nullptr;
        }
        if (combined.empty() || !atlas)
            return host::gfx::VkDeviceContext::PresentHud{};
        g_drawn.fetch_add(1, std::memory_order_relaxed);
        return host::gfx::VkDeviceContext::PresentHud{combined, atlas};
    });
}

void kc_overlay_toggle() {
    const bool on = !kc::g_overlay.load(std::memory_order_acquire);
    kc::g_overlay.store(on, std::memory_order_release);
    kc::sampler().want(on);
    {
        std::lock_guard<std::mutex> lk(kc::g_menu_mu);
        if (kc::g_menu_state.ready)
            kc::g_menu_state.items[4].at = on ? 1 : 0;
    }
    host::app::runlog_line(false, "King Crimson: performance overlay %s (F9)", on ? "on" : "off");
}

int kc_menu_input(int kind, uint32_t sc, bool down, bool repeat) {
    constexpr uint32_t kRet = 40, kEsc = 41, kF9 = 66, kF10 = 67, kRight = 79, kLeft = 80, kDown = 81, kUp = 82,
                       kPadEnter = 88;
    if (kind == 0 && sc == kF10) {
        if (!down || repeat)
            return 1;
        std::lock_guard<std::mutex> lk(kc::g_menu_mu);
        kc::menu_init_locked();
        if (!kc::g_menu_open.load(std::memory_order_acquire)) {
            kc::g_menu_state.status.clear();
            kc::g_menu_open.store(true, std::memory_order_release);
            host::app::runlog_line(false, "King Crimson: settings menu opened (F10)");
            return 2;
        }
        kc::close_menu_locked();
        return 1;
    }
    if (!kc::g_menu_open.load(std::memory_order_acquire))
        return 0;
    if (kind != 0 || !down)
        return 1; // the menu holds the mouse and key releases while it is open
    if (sc == kF9 && !repeat) {
        kc_overlay_toggle();
        return 1;
    }
    std::lock_guard<std::mutex> lk(kc::g_menu_mu);
    kc::Menu& m = kc::g_menu_state;
    const int n = int(m.items.size());
    if (sc == kUp) {
        m.sel = (m.sel + n - 1) % n;
    } else if (sc == kDown) {
        m.sel = (m.sel + 1) % n;
    } else if (sc == kLeft || sc == kRight) {
        kc::Item& it = m.items[size_t(m.sel)];
        const int k = int(it.options.size());
        it.at = (it.at + (sc == kRight ? 1 : k - 1)) % k;
        m.dirty = true;
        kc::apply_live_locked(it);
        m.status = it.live ? "Applied now" : it.at != it.launched ? "Takes effect at the next launch" : "As launched";
        if (!std::strcmp(it.key, "NATIV64_VKX_DLSS_FG") && it.live && it.at != 0 && it.at != it.launched)
            m.status = "Frame generation stays at the launched mode until the next launch";
    } else if (sc == kRet || sc == kPadEnter) {
        std::string why;
        m.status = kc::save_locked(why) ? "Saved" : why;
        m.dirty = false;
    } else if (sc == kEsc) {
        kc::close_menu_locked();
    }
    return 1;
}

} // namespace vkx

extern "C" int32_t vkx_hud(int32_t set_level, VkxHudState* out) {
    if (set_level >= VKX_HUD_OFF && set_level <= VKX_HUD_FULL)
        g_level.store(uint8_t(set_level), std::memory_order_release);
    if (!out)
        return 0;
    if (out->struct_size < sizeof(VkxHudState))
        return -1;
    out->level = g_level.load(std::memory_order_acquire);
    out->corner = g_corner.load(std::memory_order_acquire);
    out->presents_drawn = g_drawn.load(std::memory_order_relaxed);
    out->notice_presents = g_notice_presents.load(std::memory_order_relaxed);
    out->compile_notice = g_notice_on.load(std::memory_order_acquire) ? 1 : 0;
    out->compiling = g_compiling.load(std::memory_order_relaxed);
    return 0;
}

// Tests (not in vkx.h, as vkx_window_test_push): presents `frames` pictures of a black width x height image of vkx's
// own through the title's present path, so the HUD feed runs as at a title's presents. The number of presents that
// completed, or -1 before vkx_start, -2 when the image could not be made.
extern "C" int32_t vkx_hud_test_present(uint32_t frames, uint32_t width, uint32_t height) {
    auto* dev = host::gfx::started() ? host::gfx::active_device() : nullptr;
    if (!dev)
        return -1;
    host::gfx::D3D12ResourceDesc desc{};
    desc.dimension = 3; // TEXTURE2D
    desc.width = width;
    desc.height = height;
    desc.depth_or_array_size = 1;
    desc.mip_levels = 1;
    desc.format = 28; // DXGI_FORMAT_R8G8B8A8_UNORM
    desc.sample_desc = {1, 0};
    desc.flags = 0x1; // ALLOW_RENDER_TARGET
    std::string why;
    host::gfx::Image* img = dev->create_image(desc, why);
    if (!img)
        return -2;
    int32_t done = 0;
    for (uint32_t i = 0; i < frames; ++i) {
        host::gfx::PresentRequest req;
        req.source = img;
        req.src_rect = host::gfx::D3D12Rect{0, 0, int32_t(width), int32_t(height)};
        bool shown = false;
        if (dev->present(req, &shown) == 0)
            ++done;
    }
    img->release();
    return done;
}

// Tests (not in vkx.h): marks the window hidden (1) or shown (0) as SDL's minimized/hidden/occluded events do, so the
// next presents take the hidden-window path (images released, not presented; gpu.present_skipped). 0, or -1 before
// vkx_start.
extern "C" int32_t vkx_window_test_hidden(int32_t hidden) {
    auto* dev = host::gfx::started() ? host::gfx::active_device() : nullptr;
    if (!dev)
        return -1;
    dev->set_window_hidden_for_test(hidden != 0);
    return 0;
}
