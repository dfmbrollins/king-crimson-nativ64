// Loads the plugin against a stand-in host and a fake game image: no game needed.
// Usage: smoke PLUGIN [LIMIT_MS]. Set XDG_DATA_HOME to a folder of its own first: the plugin writes its log there.
// With LIMIT_MS, no tick may take longer (the plugin runs on the game's thread).
// Checks: init, the decoder import swap and pass-through, ticks without the radio object, the player reading songs.
#include <vise.h>
#include <vise/game_ui.hpp>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <sys/mman.h>
#include <unistd.h>

#define GAME_ABI __attribute__((ms_abi))
static vise_tick_fn g_tick;
static int g_enq, g_deq, g_hooks;
static uint8_t* g_image;
static const size_t kImage = 0x10000000;

static GAME_ABI int32_t fake_enqueue(void*, const uint8_t*, uint32_t* total) { ++g_enq; if (total) *total = 7; return 0; }
static GAME_ABI int32_t fake_dequeue(void*, uint8_t*) { ++g_deq; return 1; }

static void VISE_CALL h_log(void*, vise_log_level_t, vise_str_view_t m) { printf("  host log: %.*s\n", (int)m.len, m.data); }
static vise_status_t VISE_CALL h_tick(void*, vise_tick_fn fn, void*, vise_handle_t* out) { g_tick = fn; out->id = 1; return VISE_OK; }
static vise_status_t VISE_CALL h_native(void*, uint64_t, vise_native_ctx_v1* c) { c->return_count = 1; c->returns[0] = 0; return VISE_OK; }
static vise_status_t VISE_CALL h_image(void*, vise_target_image_info_v1* o) { o->base_address = (uint64_t)(uintptr_t)g_image; o->image_size = kImage; return VISE_OK; }
static vise_status_t VISE_CALL h_hook(void*, const vise_hook_desc_v1* d, vise_handle_t* out)
{
    ++g_hooks;
    if (memcmp(g_image + d->target_rva, d->expected, d->expected_len) != 0) return VISE_ERR_NOT_FOUND;
    out->id = 100 + g_hooks;
    return VISE_ERR_NOT_SUPPORTED;   // the stand-in cannot hook; the plugin must carry on
}
static vise_status_t VISE_CALL h_cap(void*, vise_str_view_t, int32_t* p) { *p = 1; return VISE_OK; }

// VISE's picture table, found by name in this program (link with -rdynamic).
static int g_pictures; static uint64_t g_picture_sum;
static vise_status_t VISE_CALL ui_picture(void*, const char* name, uint32_t w, uint32_t h, const uint8_t* rgba, size_t n, uint64_t* key)
{
    ++g_pictures;
    uint64_t sum = 1469598103934665603ull;
    for (size_t i = 0; i < n; ++i) sum = (sum ^ rgba[i]) * 1099511628211ull;
    printf("  picture %s %ux%u, %zu bytes, %016llx\n", name, w, h, n, (unsigned long long)sum);
    g_picture_sum ^= sum; *key = 0x1000 + g_pictures;
    return VISE_OK;
}
extern "C" __attribute__((visibility("default"))) int VISE_CALL vise_core_get_gameui_api(void* out, uint32_t size)
{
    static vise_gameui_api_v1 api{};
    api.size = sizeof api; api.ctx = &api; api.picture_rgba = &ui_picture;
    memcpy(out, &api, size < sizeof api ? size : sizeof api);
    return 1;
}

int main(int argc, char** argv)
{
    if (argc < 2) return 2;
    g_image = (uint8_t*)mmap(nullptr, kImage, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    void* enq = (void*)&fake_enqueue; void* deq = (void*)&fake_dequeue;
    memcpy(g_image + 0x6794158, &enq, 8);
    memcpy(g_image + 0x6794148, &deq, 8);
    mprotect(g_image + 0x6794000, 0x1000, PROT_READ);   // the import table is read-only in the game

    vise_host_api_v1 host{};
    host.size = sizeof host; host.abi_major = VISE_ABI_MAJOR; host.abi_minor = VISE_ABI_MINOR;
    host.log = h_log; host.register_tick = h_tick; host.invoke_native = h_native; host.target_image = h_image;
    host.register_hook = h_hook; host.query_capability = h_cap;

    void* so = dlopen(argv[1], RTLD_NOW);
    if (!so) { printf("dlopen: %s\n", dlerror()); return 1; }
    auto init = (vise_plugin_entry_fn)dlsym(so, "vise_plugin_init");
    auto stop = (vise_plugin_shutdown_fn)dlsym(so, "vise_plugin_shutdown");
    vise_plugin_info_v1 info{};
    using Clock = std::chrono::steady_clock;
    auto ms = [](Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); };
    const auto t_init = Clock::now();
    const vise_status_t st = init(&host, &info);
    printf("init took %.1f ms, hooks asked for: %d\n", ms(Clock::now() - t_init), g_hooks);
    printf("init: %s, plugin %.*s %.*s\n", vise_status_name(st), (int)info.name.len, info.name.data, (int)info.version.len, info.version.data);
    if (st != VISE_OK || !g_tick) return 1;
    usleep(1500000);   // the game's start: the world's first tick comes much later than this
    double worst = 0, sum = 0; int worst_at = 0;
    for (int i = 0; i < 200; ++i) {
        const auto a = Clock::now(); g_tick(nullptr, 0.016); const double d = ms(Clock::now() - a);
        sum += d; if (d > worst) { worst = d; worst_at = i; }
        usleep(10000);
    }
    printf("ticks: longest %.2f ms (tick %d), all 200 together %.1f ms, pictures %d (%016llx)\n", worst, worst_at, sum, g_pictures, (unsigned long long)g_picture_sum);

    // The game's calls now go through the plugin and reach the decoder unchanged.
    using Enq = GAME_ABI int32_t (*)(void*, const uint8_t*, uint32_t*);
    using Deq = GAME_ABI int32_t (*)(void*, uint8_t*);
    Enq e; Deq d;
    memcpy(&e, g_image + 0x6794158, 8); memcpy(&d, g_image + 0x6794148, 8);
    const bool swapped = (void*)e != enq && (void*)d != deq;
    uint8_t cmd[128] = {}; uint32_t kind = 3, total = 0; memcpy(cmd, &kind, 4);
    uint8_t res[128] = {};
    const int32_t r1 = e((void*)0x1234, cmd, &total), r2 = d((void*)0x1234, res), r3 = e((void*)0x1234, nullptr, &total);
    printf("imports swapped: %d, enqueue -> %d (total %u, reached decoder %d times), dequeue -> %d (reached %d)\n", swapped, r1, total, g_enq, r2, g_deq);
    stop(&host);
    memcpy(&e, g_image + 0x6794158, 8);
    printf("imports restored at shutdown: %d\n", (void*)e == enq);
    const bool ok = swapped && r1 == 0 && r3 == 0 && total == 7 && g_enq == 2 && r2 == 1 && g_deq == 1 && (void*)e == enq && g_hooks >= 2 && (argc < 3 || worst <= atof(argv[2]));
    printf(ok ? "PASS\n" : "FAIL\n");
    return ok ? 0 : 1;
}
