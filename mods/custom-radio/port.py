#!/usr/bin/env python3
"""Makes the Linux copies of the upstream files this plugin reuses (gen/), with the Windows-only
lines replaced. Every replacement must match, so an upstream change that moves them is noticed."""
import pathlib, sys
up = pathlib.Path(sys.argv[1]) / "src"
out = pathlib.Path(__file__).parent / "gen"
out.mkdir(exist_ok=True)

def port(name, edits):
    t = (up / name).read_text(encoding="utf-8")
    for old, new, *count in edits:
        n = t.count(old)
        want = count[0] if count else 1
        if n != want:
            sys.exit(f"{name}: expected {want} of {old!r}, found {n}")
        t = t.replace(old, new)
    (out / name).write_text(t, encoding="utf-8")

for plain in ("game_audio.hpp", "station_table.inc"):
    (out / plain).write_text((up / plain).read_text(encoding="utf-8"), encoding="utf-8")

# The module's functions again, to declare once per station (src/audio_api.cpp sets FM_INSTANCE).
api = (up / "game_audio.hpp").read_text(encoding="utf-8")
for old, new in (("#pragma once\n", ""), ('#include "radio_engine.hpp"\n', ""), ("namespace fm {", "namespace FM_INSTANCE {"),
                 ("LogFn log", "void (*log)(const char* fmt, ...)")):
    if api.count(old) != 1:
        sys.exit(f"game_audio.hpp: expected one {old!r}")
    api = api.replace(old, new)
(out / "game_audio_api.inc").write_text(api, encoding="utf-8")

port("game_audio.cpp", [
    ('#include "wheel_probe.hpp"   // find_game_base\n', '#include "port.hpp"\n'),
    # One copy of this file is compiled per station (-Dfm=fm_sN); the 26 MB of fingerprints are shared.
    ("std::vector<std::pair<uint64_t, uint32_t>> g_index;\n",
     "std::vector<std::pair<uint64_t, uint32_t>>& g_index = fmport::shared_index(0);\n"),
    ("std::vector<std::pair<uint64_t, uint32_t>> g_dj_index;\n",
     "std::vector<std::pair<uint64_t, uint32_t>>& g_dj_index = fmport::shared_index(1);\n"),
    # Upstream's fallback "a Back Country song nobody else plays, while Custom is heard, is Custom's" cannot hold
    # with several stations sharing those songs: each station then took the others' streams. A stream is a
    # station's only when its length is that of the station's own hidden song.
    ("                    g_custom_playing.load() &&\n                    std::fabs(g_station_len[kCustomSource].load() - ci.seconds) > kSameLength) {",
     "                    false && g_custom_playing.load() &&\n                    std::fabs(g_station_len[kCustomSource].load() - ci.seconds) > kSameLength) {"),
    ("    if (!load_index(index_path, g_index)) {", "    if (g_index.empty() && !load_index(index_path, g_index)) {"),
    ("        if (load_index(dj, g_dj_index)) {", "        if (!g_dj_index.empty() || load_index(dj, g_dj_index)) {"),
    ("using EnqueueFn = HRESULT (*)(", "using EnqueueFn = HRESULT (GAME_ABI *)("),
    ("using DequeueFn = HRESULT (*)(", "using DequeueFn = HRESULT (GAME_ABI *)("),
    ("    SYSTEMTIME t;\n    GetLocalTime(&t);\n",
     "    struct { int wHour, wMinute, wSecond, wMilliseconds; } t{};\n"),
    ("    static LARGE_INTEGER f{};\n    if (!f.QuadPart) QueryPerformanceFrequency(&f);\n"
     "    LARGE_INTEGER t;\n    QueryPerformanceCounter(&t);\n"
     "    return (uint64_t)(t.QuadPart / (double)f.QuadPart * 1e6);\n",
     "    timespec ts;\n    clock_gettime(CLOCK_MONOTONIC, &ts);\n"
     "    return (uint64_t)ts.tv_sec * 1000000ull + (uint64_t)ts.tv_nsec / 1000ull;\n"),
    ("    __try { memcpy(dst, src, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }\n",
     "    return safe_read(src, dst, n);\n"),
    ("    __try { memset(dst, 0, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }\n",
     "    static const uint8_t zeros[4096] = {};\n"
     "    for (size_t o = 0; o < n; o += sizeof zeros)\n"
     "        if (!safe_write((uint8_t*)dst + o, zeros, n - o < sizeof zeros ? n - o : sizeof zeros)) return false;\n"
     "    return true;\n"),
    ("HRESULT hooked_enqueue(void* h, const uint8_t* cmd, uint32_t* total)\n{",
     "GAME_ABI HRESULT hooked_enqueue(void* h, const uint8_t* cmd, uint32_t* total)\n{"),
    ("HRESULT hooked_dequeue(void* h, uint8_t* result)\n{",
     "GAME_ABI HRESULT hooked_dequeue(void* h, uint8_t* result)\n{"),
    ("    MEMORY_BASIC_INFORMATION mbi{};\n"
     "    if (!p || !VirtualQuery(p, &mbi, sizeof mbi) || mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)))\n"
     "        return false;\n"
     "    if (exec && !(mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)))\n"
     "        return false;\n"
     "    return static_cast<const uint8_t*>(p) + n <= static_cast<const uint8_t*>(mbi.BaseAddress) + mbi.RegionSize;\n",
     "    return port_mapped(p, n, exec);\n"),
    ("    DWORD prot = 0;\n"
     "    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &prot)) return false;\n"
     "    *old = InterlockedExchangePointer(slot, fn);\n"
     "    DWORD ignored = 0;\n"
     "    VirtualProtect(slot, sizeof(void*), prot, &ignored);\n"
     "    return true;\n",
     "    return port_swap_pointer(slot, fn, old);\n"),
])
# The picture encoder alone (BC7 blocks in the console's tiled layout), without the Windows image loading.
logo = (up / "custom_logo.cpp").read_text(encoding="utf-8")
a, b = logo.find("// ---- BC7 mode 6"), logo.find("// ---- the game's DirectStorage")
if a < 0 or b < a:
    sys.exit("custom_logo.cpp: the encoder's section was not found")
(out / "logo_encode.inc").write_text(logo[a:b], encoding="utf-8")
print("gen/ written")
