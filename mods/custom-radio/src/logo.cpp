// The station borrows the logo slot of Thrillbilly Mud Club Radio, a hidden station that is not on the
// wheel. The game reads that logo's texture (256x256 BC7, tiled) with one DirectStorage request from
// ttdb_ui.ttpf; the plugin passes that request on reading the encoded picture from memory instead.
// Nothing on disk changes. The hooks follow upstream's custom_logo.cpp; nativ64's DirectStorage
// (nativ64-gpu/src/xcrdapi.rs) has the console's method order and request layout it expects.
#include "logo.hpp"
#include "port.hpp"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_NO_HDR
#define STBI_NO_PIC
#define STBI_NO_PNM
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#include "stb_image.h"
#pragma GCC diagnostic pop

namespace fm {
namespace {

constexpr int kSize = 256;                 // pixels
constexpr int kBlocks = kSize / 4;         // 64 x 64 BC7 blocks
constexpr size_t kTexBytes = 65536;

#include "logo_encode.inc"   // encode_block, tiled_offset (upstream)

// The picture, centred and scaled to fill 256x256 keeping its shape (area-averaged, alpha-weighted).
bool load_rgba(const std::string& path, std::vector<uint8_t>& rgba, std::string& error)
{
    return logo_load_rgba(path, rgba, error);
}

} // namespace

bool logo_load_rgba(const std::string& path, std::vector<uint8_t>& rgba, std::string& error)
{
    int w = 0, h = 0, n = 0;
    stbi_uc* px = stbi_load(path.c_str(), &w, &h, &n, 4);
    if (!px) { error = std::string("cannot read the picture (") + (stbi_failure_reason() ? stbi_failure_reason() : "unknown") + ")"; return false; }
    if (w < 1 || h < 1 || w > 16384 || h > 16384) { stbi_image_free(px); error = "the picture's size is not usable"; return false; }
    rgba.assign(size_t(kSize) * kSize * 4, 0);
    const double side = std::min(w, h);           // the centred square that is kept
    const double x0 = (w - side) / 2.0, y0 = (h - side) / 2.0, step = side / kSize;
    for (int y = 0; y < kSize; ++y)
        for (int x = 0; x < kSize; ++x) {
            const double fx0 = x0 + x * step, fy0 = y0 + y * step, fx1 = fx0 + step, fy1 = fy0 + step;
            double acc[4] = {}, area = 0;
            for (int sy = (int)std::floor(fy0); sy < (int)std::ceil(fy1); ++sy)
                for (int sx = (int)std::floor(fx0); sx < (int)std::ceil(fx1); ++sx) {
                    const double cw = std::min<double>(sx + 1, fx1) - std::max<double>(sx, fx0);
                    const double ch = std::min<double>(sy + 1, fy1) - std::max<double>(sy, fy0);
                    if (cw <= 0 || ch <= 0) continue;
                    const stbi_uc* s = px + (size_t(std::clamp(sy, 0, h - 1)) * w + std::clamp(sx, 0, w - 1)) * 4;
                    const double a = cw * ch, alpha = s[3] / 255.0;
                    for (int c = 0; c < 3; ++c) acc[c] += a * alpha * s[c];
                    acc[3] += a * alpha;
                    area += a;
                }
            uint8_t* d = &rgba[(size_t(y) * kSize + x) * 4];
            if (acc[3] > 1e-9) for (int c = 0; c < 3; ++c) d[c] = (uint8_t)std::clamp(std::lround(acc[c] / acc[3]), 0l, 255l);
            d[3] = area > 0 ? (uint8_t)std::clamp(std::lround(255.0 * acc[3] / area), 0l, 255l) : 0;
        }
    stbi_image_free(px);
    return true;
}

namespace {

// ---- the game's DirectStorage (see upstream for the layout) ----
struct DsRequest {
    uint64_t options;
    void* destination;
    uint64_t page_offset;
    uint32_t destination_size;
    uint32_t pad0;
    const void* source;          // a file object, or with kMemorySource an address
    uint64_t offset;
    uint32_t source_size;
    uint32_t intermediate_size;
    uint64_t tag;
    const char* name;
};
static_assert(sizeof(DsRequest) == 0x48, "DirectStorage request layout");
struct DsQueueDesc {
    uint64_t source_type;
    uint16_t capacity;
    int8_t priority;
    const char* name;
    uint64_t unknown;
};
struct Guid { uint32_t a; uint16_t b, c; uint8_t d[8]; };

constexpr uint64_t kZlib = 1;
constexpr uint64_t kBcpack = 0xFull << 1;
constexpr uint64_t kPageDestination = 1ull << 21;
constexpr uint64_t kMemorySource = 1ull << 22;
// GTA VI 1.0.2.1: where XCRDAPI.dll!DStorageGetFactory's address is kept, and where the logo's packed
// data lies in ttdb_ui.ttpf.
constexpr uintptr_t kGetFactoryIatRva = 0x6793FB8;
constexpr uint64_t kLogoOffset = 0xDE2B600;
constexpr uint32_t kLogoPacked = 55167;
constexpr Guid kFactoryIid = {0x62959D11, 0xD45F, 0x4884, {0xA0, 0xA3, 0xF7, 0x86, 0x2E, 0xA2, 0x43, 0xAE}};
constexpr int kOpenFileSlot = 4, kCreateQueueSlot = 10, kEnqueueSlot = 3;

using GetFactoryFn = HRESULT (GAME_ABI *)(const Guid*, void**);
using OpenFileFn = HRESULT (GAME_ABI *)(void*, const char16_t*, const Guid*, void**);
using CreateQueueFn = HRESULT (GAME_ABI *)(void*, const DsQueueDesc*, const Guid*, void**);
using EnqueueFn = void (GAME_ABI *)(void*, const DsRequest*);

LogFn g_log = nullptr;
std::thread g_thread;
std::atomic<bool> g_stop{false};
std::vector<uint8_t> g_picture;                // the encoded picture; set before the hooks go in
std::atomic<OpenFileFn> g_open_file{nullptr};
std::atomic<EnqueueFn> g_enqueue{nullptr};
void** g_open_file_slot = nullptr;
void** g_enqueue_slot = nullptr;
std::atomic<void*> g_ui_files[8]{};            // ttdb_ui.ttpf's file objects, as they are opened
std::atomic<int> g_logged{0}, g_swapped{0};
std::atomic<bool> g_seen_read{false};

bool ends_with_ui_pool(const char16_t* path)
{
    static constexpr char kName[] = "ttdb_ui.ttpf";
    constexpr size_t n = sizeof kName - 1;
    char16_t tail[n + 1];
    size_t len = 0;
    for (; len < 4096; ++len) {
        char16_t c;
        if (!safe_read(path + len, &c, 2)) return false;
        if (!c) break;
    }
    if (len < n || !safe_read(path + len - n - (len > n ? 1 : 0), tail, (n + (len > n ? 1 : 0)) * 2)) return false;
    const char16_t* t = tail + (len > n ? 1 : 0);
    for (size_t i = 0; i < n; ++i)
        if ((t[i] < 128 ? (char)tolower((int)t[i]) : '?') != kName[i]) return false;
    return len == n || tail[0] == u'\\' || tail[0] == u'/';
}

GAME_ABI HRESULT hooked_open_file(void* factory, const char16_t* path, const Guid* iid, void** out)
{
    const HRESULT hr = g_open_file.load()(factory, path, iid, out);
    if (!FAILED(hr) && path && out && *out && ends_with_ui_pool(path)) {
        for (auto& slot : g_ui_files) {
            void* expected = nullptr;
            if (slot.compare_exchange_strong(expected, *out)) break;
        }
    }
    return hr;
}

// 0: not the texture; 1: the texture's request from a known ttdb_ui.ttpf; 2: from a file not seen opened.
int logo_request(const DsRequest& r)
{
    if (r.offset != kLogoOffset || r.source_size != kLogoPacked || r.destination_size != kTexBytes) return 0;
    // Under nativ64 the read goes to a page list (kPageDestination), on Windows runners to an address: both
    // take a memory source, so either is the logo.
    if (r.options & (kMemorySource | kBcpack) || !(r.options & kZlib)) return 0;
    bool any_known = false;
    for (auto& slot : g_ui_files) {
        void* f = slot.load();
        if (!f) break;
        any_known = true;
        if (f == r.source) return 1;
    }
    return any_known ? 0 : 2;
}

GAME_ABI void hooked_enqueue(void* queue, const DsRequest* request)
{
    const EnqueueFn next = g_enqueue.load();
    if (!g_seen_read.exchange(true)) g_log("logo: the game's DirectStorage reads now pass through the plugin");
    DsRequest r;
    if (request && safe_read(request, &r, sizeof r) && r.offset == kLogoOffset) {
        if (const int how = logo_request(r)) {
            DsRequest mine = r;
            mine.options = (r.options & ~kZlib) | kMemorySource;
            mine.source = g_picture.data();
            mine.offset = 0;
            mine.source_size = uint32_t(kTexBytes);
            mine.intermediate_size = 0;
            if (g_swapped.fetch_add(1) < 4)
                g_log("logo: the game is loading the logo texture (options %llX); it gets your picture%s", (unsigned long long)r.options,
                      how == 2 ? " (the pool file was opened before the plugin started; matched by position)" : "");
            next(queue, &mine);
            return;
        }
        if (g_logged.fetch_add(1) < 4)
            g_log("logo: a read at the logo's position that is not the logo (options %llX, %u -> %u bytes); left alone",
                  (unsigned long long)r.options, r.source_size, r.destination_size);
    }
    next(queue, request);
}

// Finds the runner's DirectStorage methods and puts the hooks in. Empty on success, else why not.
std::string install_hooks()
{
    uint8_t* const game = find_game_base();
    if (!game) return "the game was not found in memory";
    auto** const iat = reinterpret_cast<void**>(game + kGetFactoryIatRva);
    if (!port_mapped(iat, sizeof(void*), false)) return "the game's DirectStorage import is not readable (another game version?)";
    auto* const get_factory = reinterpret_cast<GetFactoryFn>(*iat);
    if (!port_mapped(reinterpret_cast<void*>(get_factory), 1, true)) return "DirectStorage is not set up yet";

    void* factory = nullptr;
    if (FAILED(get_factory(&kFactoryIid, &factory)) || !port_mapped(factory, sizeof(void*), false))
        return "DirectStorage did not hand out its factory";
    auto** const factory_methods = *static_cast<void***>(factory);
    if (!port_mapped(factory_methods, sizeof(void*) * (kCreateQueueSlot + 1), false)) return "DirectStorage's factory looks different";

    // A queue of our own shows the method table every queue shares. It stays open and empty.
    const DsQueueDesc desc{0, 128, 0, "custom-radio logo", 1};
    void* queue = nullptr;
    auto* const create_queue = reinterpret_cast<CreateQueueFn>(factory_methods[kCreateQueueSlot]);
    if (!port_mapped(reinterpret_cast<void*>(create_queue), 1, true) ||
        FAILED(create_queue(factory, &desc, nullptr, &queue)) || !port_mapped(queue, sizeof(void*), false))
        return "DirectStorage did not make a queue";
    auto** const queue_methods = *static_cast<void***>(queue);
    if (!port_mapped(queue_methods, sizeof(void*) * (kEnqueueSlot + 1), false) ||
        !port_mapped(queue_methods[kEnqueueSlot], 1, true) || !port_mapped(factory_methods[kOpenFileSlot], 1, true))
        return "DirectStorage's queue looks different";

    g_enqueue = reinterpret_cast<EnqueueFn>(queue_methods[kEnqueueSlot]);
    g_open_file = reinterpret_cast<OpenFileFn>(factory_methods[kOpenFileSlot]);
    void* old = nullptr;
    if (!port_swap_pointer(&factory_methods[kOpenFileSlot], reinterpret_cast<void*>(&hooked_open_file), &old))
        return "cannot change DirectStorage's file method";
    g_open_file_slot = &factory_methods[kOpenFileSlot];
    if (!port_swap_pointer(&queue_methods[kEnqueueSlot], reinterpret_cast<void*>(&hooked_enqueue), &old)) {
        port_swap_pointer(g_open_file_slot, reinterpret_cast<void*>(g_open_file.load()), &old);
        g_open_file_slot = nullptr;
        return "cannot change DirectStorage's queue method";
    }
    g_enqueue_slot = &queue_methods[kEnqueueSlot];
    return {};
}

void worker()
{
    std::string error;
    for (int tries = 0; !g_stop.load(); ++tries) {
        error = install_hooks();
        if (error.empty()) {
            g_log("logo: your picture is ready (%zu bytes); the game gets it when it loads the logo", g_picture.size());
            return;
        }
        if (tries >= 60) break;
        for (int i = 0; i < 10 && !g_stop.load(); ++i) Sleep(100);
    }
    if (!g_stop.load()) g_log("logo: %s; the station shows a borrowed logo", error.c_str());
}

} // namespace

std::vector<uint8_t> logo_encode(const std::string& image_path, std::string& error)
{
    std::vector<uint8_t> rgba;
    if (!load_rgba(image_path, rgba, error)) return {};
    std::vector<uint8_t> tiled(kTexBytes);
    int px[16][4];
    for (int by = 0; by < kBlocks; ++by)
        for (int bx = 0; bx < kBlocks; ++bx) {
            for (int i = 0; i < 16; ++i) {
                const uint8_t* s = &rgba[(size_t(by * 4 + i / 4) * kSize + bx * 4 + i % 4) * 4];
                for (int c = 0; c < 4; ++c) px[i][c] = s[c];
            }
            encode_block(px, &tiled[tiled_offset(bx, by)]);
        }
    return tiled;
}

bool logo_start(LogFn log, const std::string& image_path)
{
    if (g_thread.joinable()) return false;
    g_log = log;
    std::string error;
    g_picture = logo_encode(image_path, error);
    if (g_picture.empty()) {
        log("logo: %s: %s; the station shows a borrowed logo", image_path.c_str(), error.c_str());
        return false;
    }
    g_stop = false;
    g_thread = std::thread(worker);
    return true;
}

void logo_stop()
{
    g_stop = true;
    if (g_thread.joinable()) g_thread.join();
    void* old = nullptr;
    if (g_enqueue_slot) port_swap_pointer(g_enqueue_slot, reinterpret_cast<void*>(g_enqueue.load()), &old);
    if (g_open_file_slot) port_swap_pointer(g_open_file_slot, reinterpret_cast<void*>(g_open_file.load()), &old);
    g_enqueue_slot = g_open_file_slot = nullptr;
}

} // namespace fm
