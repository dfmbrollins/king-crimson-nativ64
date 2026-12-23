// See wheel.hpp. Offsets as upstream found them on the PC / Xbox build 1.0.2.1:
//   radio object pointer  image+0x0AB5CDF8
//   UI table / count      +0x008 / +0x010 (u16 count, u16 capacity), 0x18-byte records {station, label, logo, 0}
//   station list          +0x040, total count +0x840, wheel count +0x964, list-changed flag +0x978
//   station: size 0x668, settings pointer +0x360, genre +0x380, self-pointers at 0 / 0x18 / 0x190 / 0x268
#include "wheel.hpp"
#include "port.hpp"

#include <windows.h>

#include <cstdio>
#include <cstring>

namespace fm {
namespace {

constexpr uintptr_t kRadioPtrRva = 0x0AB5CDF8;
constexpr uint32_t O_TAB = 0x8, O_TAB_CNT = 0x10, O_LIST = 0x40, O_COUNT = 0x840, O_WHEEL = 0x964, O_CHANGE = 0x978;
constexpr uint32_t ST_SIZE = 0x668, ST_ASSET = 0x360, ST_GENRE = 0x380;
constexpr uint32_t AS_OFF = 0x700, AS_MAX = 0x400;
constexpr uint32_t kDonorLogoStation = 0x914C61B6u;      // a stock logo for stations without a picture
constexpr uint32_t kHiddenLogoStation = 0xFD094486u;     // radio_mudclub: hidden, its logo texture is replaced
constexpr uint32_t kSongStation = 0xF2082835u;           // radio_back_country: the songs our stations stream
constexpr size_t kTabBytes = 0x4000;

uintptr_t g_obj = 0;
uint8_t* g_tab = nullptr;   // the UI table, once it has been moved to memory of ours

bool rd(uintptr_t a, void* out, size_t n) { return a >= 0x10000 && safe_read(reinterpret_cast<const void*>(a), out, n); }
bool wr(uintptr_t a, const void* in, size_t n) { return a >= 0x10000 && safe_write(reinterpret_cast<void*>(a), in, n); }
uint64_t rq(uintptr_t a) { uint64_t v = 0; rd(a, &v, 8); return v; }
uint32_t rd32(uintptr_t a) { uint32_t v = 0; rd(a, &v, 4); return v; }

uint32_t station_hash(uintptr_t s)
{
    const uint64_t a = rq(s + ST_ASSET);
    return a ? rd32((uintptr_t)a + 8) : 0;
}

bool find_object(LogFn L)
{
    uint8_t* base = find_game_base();
    if (!base) return false;
    g_obj = (uintptr_t)rq((uintptr_t)base + kRadioPtrRva);
    static bool said = false;
    if (!g_obj) { if (!said) L("wheel: radio object not created yet, waiting"); said = true; return false; }
    return true;
}

bool template_layout(uintptr_t s)
{
    return rq(s) == s && rq(s + 0x18) == s + 0x20 && rq(s + 0x190) == s + 0x198 && rq(s + 0x268) == s + 0x270;
}

// The station's record in the wheel's UI table: appended, or refreshed if it is there.
void ui_entry(LogFn L, const WheelStation& s)
{
    uintptr_t tab = (uintptr_t)rq(g_obj + O_TAB);
    uint16_t cnt = 0, cap = 0;
    rd(g_obj + O_TAB_CNT, &cnt, 2);
    rd(g_obj + O_TAB_CNT + 2, &cap, 2);
    if (!tab || !cnt || cnt > 200) { L("wheel: ui table not as expected (%u)", cnt); return; }

    auto find_logo = [&](uint32_t hash) -> uint64_t {
        for (uint16_t i = 0; i < cnt; ++i)
            if (rd32(tab + i * 0x18u) == hash) return rq(tab + i * 0x18u + 8);
        return 0;
    };
    uint64_t logo = s.logo;
    if (!logo && s.hidden_logo) logo = find_logo(kHiddenLogoStation);
    if (!logo) logo = find_logo(kDonorLogoStation);

    for (uint16_t i = 0; i < cnt; ++i)
        if (rd32(tab + i * 0x18u) == s.hash) {
            wr(tab + i * 0x18u + 4, &s.label, 4);
            if (logo) wr(tab + i * 0x18u + 8, &logo, 8);
            L("wheel: station %08X: ui record %u refreshed (label %08X, logo %016llX)", s.hash, i, s.label, (unsigned long long)logo);
            return;
        }

    uint8_t rec[0x18] = {};
    memcpy(rec, &s.hash, 4);
    memcpy(rec + 4, &s.label, 4);
    memcpy(rec + 8, &logo, 8);
    const uint16_t c1 = cnt + 1;
    if ((cap > cnt && cap < 1024) || (tab == (uintptr_t)g_tab && (c1 + 1u) * 0x18u <= kTabBytes)) {
        // Room in the array (the game's own, or our copy): append in place.
        bool ok = wr(tab + cnt * 0x18u, rec, sizeof rec) && wr(g_obj + O_TAB_CNT, &c1, 2);
        if (ok && cap <= cnt) ok = wr(g_obj + O_TAB_CNT + 2, &c1, 2);
        L("wheel: station %08X: ui record appended at %u (label %08X, logo %016llX) %s", s.hash, cnt, s.label,
          (unsigned long long)logo, ok ? "ok" : "FAILED");
        return;
    }
    // Full: move the table to a larger copy of ours. The game's array is left allocated.
    if (!g_tab) g_tab = static_cast<uint8_t*>(VirtualAlloc(nullptr, kTabBytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!g_tab || (cnt + 1u) * 0x18u > kTabBytes || tab == (uintptr_t)g_tab) { L("wheel: ui table copy failed"); return; }
    if (!rd(tab, g_tab, cnt * 0x18u)) { L("wheel: ui table unreadable"); return; }
    memcpy(g_tab + cnt * 0x18u, rec, sizeof rec);
    const uint64_t nt = (uint64_t)(uintptr_t)g_tab;
    bool ok = wr(g_obj + O_TAB, &nt, 8) && wr(g_obj + O_TAB_CNT, &c1, 2);
    if (ok && cap >= cnt && cap < 1024) ok = wr(g_obj + O_TAB_CNT + 2, &c1, 2);
    L("wheel: station %08X: ui table moved to %p with its record (label %08X, logo %016llX) %s", s.hash, g_tab, s.label,
      (unsigned long long)logo, ok ? "ok" : "FAILED");
}

// A copy of the template station, reset to an idle one that keeps the template's songs (the game streams
// one of them on our station, and game_audio.cpp replaces its sound).
bool build_clone(LogFn L, WheelStation& s, uintptr_t tpl)
{
    if (!s.clone) {
        s.clone = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (!s.clone) { L("wheel: no memory for the station"); return false; }
    }
    uint8_t* const g = s.clone;
    memset(g, 0, 0x1000);
    if (!rd(tpl, g, ST_SIZE)) { L("wheel: template unreadable"); return false; }
    const uintptr_t c = (uintptr_t)g;
    int rebased = 0;
    for (uint32_t k = 0; k + 8 <= ST_SIZE; k += 8) {
        uint64_t v;
        memcpy(&v, g + k, 8);
        if (v >= tpl && v < tpl + ST_SIZE) { v = c + (v - tpl); memcpy(g + k, &v, 8); ++rebased; }
    }
    auto put32 = [&](uint32_t o, uint32_t v) { memcpy(g + o, &v, 4); };
    auto put64 = [&](uint32_t o, uint64_t v) { memcpy(g + o, &v, 8); };
    put32(0x14, 0);
    memset(g + 0x20, 0, 0x100);
    put32(0x120, 10); put64(0x124, 0); put32(0x12C, 0);
    put64(0x330, 0xFFFFFFFFull); put32(0x338, 0); put64(0x340, 0x7F); put64(0x348, 0x7F);
    memset(g + 0x350, 0, 0x10);
    memset(g + 0x368, 0, 0x38);                 // playback state after the settings pointer, the genre too
    put64(0x3A0, 0xBFF0000000000000ull);        // -1.0
    memset(g + 0x3E7, 0, 0x60A - 0x3E7);
    put32(0x61C, 0xFFFFFFFFu);                  // no physical slot

    // Settings (RadioStationSettings): a copy with our hash and without its own track lists.
    const uintptr_t asset = (uintptr_t)rq(tpl + ST_ASSET);
    uint8_t as[AS_MAX] = {};
    if (!asset || !rd(asset, as, AS_MAX)) { L("wheel: template settings unreadable"); return false; }
    uint32_t alen = AS_MAX;
    for (uint32_t k = 12; k + 5 <= AS_MAX; ++k)
        if (as[k] == 0x10 && as[k + 2] == 0xa0 && as[k + 3] == 0xaa && as[k + 4] == 0xaa) { alen = k; break; }
    memcpy(as + 8, &s.hash, 4);
    if (alen > 0x48) { memset(as + 0x3c, 0, 4); memset(as + 0x40, 0, alen - 0x40); }
    memset(as + 0x38, 0, 4);
    memcpy(g + AS_OFF, as, alen);
    const uint64_t ca = c + AS_OFF;
    memcpy(g + ST_ASSET, &ca, 8);
    L("wheel: station %08X: copy %p of template %llx (%d self-pointers rebased, settings %u bytes)", s.hash, g,
      (unsigned long long)tpl, rebased, alen);
    s.built = true;
    return true;
}

} // namespace

bool wheel_on_wheel(const WheelStation& s)
{
    if (!g_obj || !s.built) return false;
    const uint32_t wheel = rd32(g_obj + O_WHEEL);
    if (wheel == 0 || wheel > 64) return false;
    for (uint32_t i = 0; i < wheel; ++i)
        if ((uintptr_t)rq(g_obj + O_LIST + 8ull * i) == (uintptr_t)s.clone) return true;
    return false;
}

void* wheel_settings(const WheelStation& s) { return s.built ? s.clone + AS_OFF : nullptr; }

void wheel_keep(const WheelStation& s)
{
    if (!s.built) return;
    uint64_t cur = 0;
    if (rd((uintptr_t)s.clone + ST_GENRE, &cur, 8) && cur != 0) {
        const uint64_t zero = 0;
        wr((uintptr_t)s.clone + ST_GENRE, &zero, 8);
    }
}

void wheel_refresh_ui(LogFn L, const WheelStation& s)
{
    if (!g_obj || !s.built) return;
    ui_entry(L, s);
    const uint8_t one = 1;
    wr(g_obj + O_CHANGE, &one, 1);
}

bool wheel_add(LogFn L, WheelStation& s)
{
    if (!find_object(L)) return false;
    if (wheel_on_wheel(s)) return true;

    const uint32_t count = rd32(g_obj + O_COUNT), wheel = rd32(g_obj + O_WHEEL);
    if (count < 100 || count > 250 || wheel < 10 || wheel > 40) {
        L("wheel: unexpected station counts (%u total, %u on the wheel); nothing touched", count, wheel);
        return false;
    }
    uint64_t list[256] = {};
    if (!rd(g_obj + O_LIST, list, 8ull * (count + 1))) { L("wheel: list unreadable"); return false; }

    if (!s.built) {
        uintptr_t tpl = 0;
        for (uint32_t i = 0; i < count && !tpl; ++i) {
            const uintptr_t st = (uintptr_t)list[i];
            if (st && station_hash(st) == kSongStation && template_layout(st)) tpl = st;
        }
        if (!tpl) {
            static int said = 0;
            if (said++ < 3) L("wheel: the Back Country station is not there to copy (or is busy); trying again");
            return false;
        }
        if (!build_clone(L, s, tpl)) return false;
    }
    for (uint32_t i = 0; i < count; ++i)
        if ((uintptr_t)list[i] == (uintptr_t)s.clone) {
            L("wheel: station %08X is in the list at %u but off the wheel (%u); not added again", s.hash, i, wheel);
            return false;
        }

    // Insert at list[wheel] and shift the off-wheel stations up by one (their order is kept).
    const uint64_t clone = (uint64_t)(uintptr_t)s.clone;
    const uint32_t c1 = count + 1, w1 = wheel + 1;
    bool ok = wr(g_obj + O_LIST + 8ull * (wheel + 1), &list[wheel], 8ull * (count - wheel));
    ok = ok && wr(g_obj + O_COUNT, &c1, 4);
    ok = ok && wr(g_obj + O_LIST + 8ull * wheel, &clone, 8);
    ok = ok && wr(g_obj + O_WHEEL, &w1, 4);
    const uint8_t one = 1;
    ok = ok && wr(g_obj + O_CHANGE, &one, 1);
    if (!ok) { L("wheel: list write failed"); return false; }
    L("wheel: station %08X added at slot %u (wheel now %u, total %u)", s.hash, wheel, w1, c1);
    ui_entry(L, s);
    return true;
}

} // namespace fm
