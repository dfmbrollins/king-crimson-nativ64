// Custom Radio for nativ64 (Linux): a station of your own music on the game's radio wheel, heard through
// the game's own sound. A VISE plugin.
//
// The station and the way its music reaches the game come from GTA6 Custom Radio by kunaiss
// (https://github.com/kunaiss/GTA-6-Custom-Radio-Station), itself a port of GTA6-FM by mastersword64:
// gen/wheel_inject.cpp and gen/game_audio.cpp are its files with the Windows calls replaced (port.py),
// and the hooks and the per-frame logic below follow its plugin.cpp, meta_hook.cpp and text_hook.cpp.
// Left out: its menus, HUD, streaming services, speakers, world mix and volume sliders.
// Added: several stations (one copy of game_audio.cpp each, wheel.cpp) with a picture each.

#include "audio_api.hpp"
#include "logo.hpp"
#include "pictures.hpp"
#include "player.hpp"
#include "port.hpp"
#include "wheel.hpp"

#include <vise.hpp>
#include <vise_game.hpp>
#include <vise_natives.hpp>

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <span>
#include <stop_token>
#include <string>
#include <thread>

namespace N = vise::natives;
namespace fs = std::filesystem;

namespace {

constexpr const char* kVersion = "0.3.2";
constexpr uint32_t kTemplateLabel = 0xFD094486u;   // a real station name, only read as a model
constexpr uint32_t kFirstHash = 0xF60CF1EAu;      // joaat("VIP_RADIO_CUSTOM"), the first station (as upstream)

vise::Host g_host(nullptr);
FILE* g_log = nullptr;
std::mutex g_log_mu;

void logf(const char* fmt, ...)
{
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    std::lock_guard<std::mutex> lk(g_log_mu);
    if (g_log) {
        timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        tm t{};
        localtime_r(&ts.tv_sec, &t);
        fprintf(g_log, "%02d:%02d:%02d.%03ld %s\n", t.tm_hour, t.tm_min, t.tm_sec, ts.tv_nsec / 1000000, line);
        fflush(g_log);
    }
}

// ---- settings (radio.ini) and the stations ----
struct Config {
    std::string name = "Custom";  // the first station, when it comes from radio.ini
    std::string music;
    std::string logo;
    bool shuffle = true;
    int volume = 100;             // 0..200 (%)
    float boost_db = 0.0f;        // extra loudness, with a limiter
    int next_key = 0x22, prev_key = 0x21;   // Page Down, Page Up
};
Config g_cfg;

struct Station {
    std::string name, music, logo;
    bool hook_logo = false;                 // its picture replaces the hidden stock logo's texture
    const fm::AudioApi* audio = nullptr;
    fm::WheelStation wheel;
    fm::Player player;
    bool sound = false;                     // its copy of the decoder hooks is in
    bool live = false;                      // its stream is being decoded: it is heard
    float len = 0, left = 0;                // the hidden song the game plays on it
    double hold_wait = 0;
    int picture_state = 0;                  // 0 = to upload, 1 = done or none
    int picture_tries = 0;
    std::vector<uint8_t> picture;           // decoded by prepare(), until it is uploaded
    std::string picture_error;
    std::atomic<void*> settings{nullptr};   // what the game resolves its hash to
    std::atomic<void*> text{nullptr};       // its name's text object
    alignas(16) uint8_t text_mem[0x800];    // +0 the text object {vtable, text pointer}, +0x100 the text
};
Station g_st[fm::kMaxStations];
std::atomic<int> g_n{0};

std::string trim(std::string s)
{
    while (!s.empty() && isspace((unsigned char)s.back())) s.pop_back();
    size_t i = 0;
    while (i < s.size() && isspace((unsigned char)s[i])) ++i;
    return s.substr(i);
}

std::string expand_home(std::string p)
{
    if (p.rfind("~/", 0) == 0)
        if (const char* h = getenv("HOME")) p = std::string(h) + p.substr(1);
    return p;
}

void load_config(const std::string& dir)
{
    const std::string path = dir + "/radio.ini";
    g_cfg.music = dir + "/music";
    g_cfg.logo = dir + "/logo.png";
    if (!fs::exists(path)) {
        std::ofstream(path) << "# Custom Radio for nativ64. Lines starting with # are notes. Restart the game after a change.\n"
                               "# Stations: every folder in " << dir << "/stations is one station.\n"
                               "# The folder's name is the station's name, its songs (.mp3 .flac .ogg .wav) go inside,\n"
                               "# and a picture named logo.png (or logo.jpg) inside is its logo on the wheel.\n"
                               "# The three lines below describe one more station, listed first, if its music folder has songs.\n"
                               "name=Custom\n"
                               "music=" << g_cfg.music << "\n"
                               "logo=" << g_cfg.logo << "\n"
                               "# 1 = random order, 0 = by file name.\n"
                               "shuffle=1\n"
                               "# Loudness of your music in percent (100 = as the files are).\n"
                               "volume=100\n"
                               "# Extra loudness in dB on top (-12..18), with a limiter. Try 3 to 6 if your songs are quieter than the game's.\n"
                               "boost_db=0\n"
                               "# Keys while a station plays: Windows key codes in decimal (34 = Page Down, 33 = Page Up).\n"
                               "next_key=34\n"
                               "previous_key=33\n";
    }
    std::ifstream in(path);
    for (std::string line; std::getline(in, line);) {
        line = trim(line);
        const size_t eq = line.find('=');
        if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
        const std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
        if (k == "name" && !v.empty()) g_cfg.name = v;
        else if (k == "music" && !v.empty()) g_cfg.music = expand_home(v);
        else if (k == "logo") g_cfg.logo = expand_home(v);
        else if (k == "shuffle") g_cfg.shuffle = atoi(v.c_str()) != 0;
        else if (k == "volume") g_cfg.volume = std::clamp(atoi(v.c_str()), 0, 200);
        else if (k == "boost_db") g_cfg.boost_db = std::clamp((float)atof(v.c_str()), -12.0f, 18.0f);
        else if (k == "next_key") g_cfg.next_key = atoi(v.c_str());
        else if (k == "previous_key") g_cfg.prev_key = atoi(v.c_str());
    }
}

bool is_song(const fs::path& p)
{
    std::string e = p.extension().string();
    for (char& c : e) c = (char)tolower((unsigned char)c);
    return e == ".mp3" || e == ".flac" || e == ".ogg" || e == ".wav";
}

bool has_songs(const std::string& dir)
{
    std::error_code ec;
    for (fs::recursive_directory_iterator it(dir, fs::directory_options::follow_directory_symlink |
                                                      fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec))
        if (it->is_regular_file(ec) && is_song(it->path())) return true;
    return false;
}

uint32_t joaat(const std::string& s)
{
    uint32_t h = 0;
    for (char ch : s) {
        h += (uint8_t)tolower((unsigned char)ch);
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}

// The stations: the one radio.ini describes (if it has songs), then every folder of stations/, by name.
void find_stations(const std::string& dir)
{
    struct Found { std::string name, music, logo; };
    std::vector<Found> found;
    if (has_songs(g_cfg.music)) found.push_back({g_cfg.name, g_cfg.music, g_cfg.logo});
    std::error_code ec;
    const std::string root = dir + "/stations";
    fs::create_directories(root, ec);
    std::vector<fs::path> folders;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_directory(ec) && it->path().filename().string().rfind('.', 0) != 0) folders.push_back(it->path());
    std::sort(folders.begin(), folders.end());
    for (const fs::path& f : folders) {
        std::string logo;
        for (const char* n : {"logo.png", "logo.jpg", "logo.jpeg", "logo.PNG", "logo.JPG"})
            if (logo.empty() && fs::exists(f / n, ec)) logo = (f / n).string();
        found.push_back({f.filename().string(), f.string(), logo});
    }
    if (found.empty()) found.push_back({g_cfg.name, g_cfg.music, g_cfg.logo});   // none yet: the first one, waiting for songs
    if ((int)found.size() > fm::kMaxStations) {
        logf("stations: %zu found, the first %d are used", found.size(), fm::kMaxStations);
        found.resize(fm::kMaxStations);
    }
    bool hook_taken = false;
    for (int k = 0; k < (int)found.size(); ++k) {
        Station& s = g_st[k];
        s.name = found[k].name;
        s.music = found[k].music;
        s.logo = !found[k].logo.empty() && fs::exists(found[k].logo, ec) ? found[k].logo : std::string();
        s.audio = &fm::audio_api(k);
        s.wheel.hash = k == 0 ? kFirstHash : joaat("VIP_RADIO_CUSTOM_" + std::to_string(k + 1));
        s.wheel.label = kTemplateLabel;   // a borrowed name until our own works
        // The first station with a picture gets it through the game's own file read (seen working); the
        // others through VISE's pictures.
        if (!s.logo.empty() && !hook_taken) {
            hook_taken = true;
            s.hook_logo = fm::logo_start(&logf, s.logo);
            s.wheel.hidden_logo = s.hook_logo;
            s.picture_state = 1;
        } else {
            s.picture_state = s.logo.empty() ? 1 : 0;
        }
        logf("station %d: \"%s\" (%08X), music %s, picture %s", k + 1, s.name.c_str(), s.wheel.hash, s.music.c_str(),
             s.logo.empty() ? "none (a stock logo)" : s.logo.c_str());
    }
    g_n = (int)found.size();
}

// ---- hook: the game finds a station by its name hash (upstream meta_hook.cpp) ----
using MetaLookupFn = void* GAME_ABI(void* store, uint32_t hash, uint32_t type);
constexpr uint64_t kMetaLookupRva = 0x4E7E0F0;
constexpr uint8_t kMetaPrologue[16] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x45,
                                       0x31, 0xC9, 0x44, 0x89, 0xC7, 0x48, 0x89, 0xCB};
MetaLookupFn* g_meta_orig = nullptr;

GAME_ABI void* meta_detour(void* store, uint32_t hash, uint32_t type)
{
    if (type == 0x36)
        for (int k = 0, n = g_n.load(std::memory_order_acquire); k < n; ++k)
            if (hash == g_st[k].wheel.hash)
                if (void* s = g_st[k].settings.load()) return s;
    return g_meta_orig(store, hash, type);
}

// ---- hook: the stations' names (upstream text_hook.cpp, the name only) ----
using DictLookupFn = void* GAME_ABI(uint32_t dict, uint32_t hash);
constexpr uint64_t kDictLookupRva = 0x4FFE10;
constexpr uint8_t kDictPrologue[14] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0x89, 0xC8, 0xF7, 0xD0, 0xA9, 0xFF, 0xFF, 0x3F, 0x00};
DictLookupFn* g_dict_orig = nullptr;
std::atomic<void*> g_text_template{nullptr};

GAME_ABI void* dict_detour(uint32_t dict, uint32_t hash)
{
    for (int k = 0, n = g_n.load(std::memory_order_acquire); k < n; ++k)
        if (hash == g_st[k].wheel.hash)
            if (void* f = g_st[k].text.load()) return f;
    void* r = g_dict_orig(dict, hash);
    if (r && hash == kTemplateLabel && !g_text_template.load()) g_text_template = r;
    return r;
}

// Builds a station's text object after the model of a real one. False: it keeps the borrowed name.
bool build_name(Station& s)
{
    const std::string& name = s.name;
    const void* t = g_text_template.load();
    uint64_t obj[2] = {};
    if (!t || !safe_read(t, obj, sizeof obj)) { logf("text: model text object unreadable"); return false; }
    const uint64_t base = (uint64_t)(uintptr_t)fm::find_game_base();
    if (obj[0] < base || obj[0] >= base + 0x10000000ull) { logf("text: model object has no vtable at +0 (%llx)", (unsigned long long)obj[0]); return false; }
    uint8_t b[64] = {};
    if (obj[1] < 0x10000 || !safe_read((const void*)(uintptr_t)obj[1], b, sizeof b)) { logf("text: model text unreadable"); return false; }
    // UTF-8 (printable bytes up to a NUL) or UTF-16 (every second byte 0)?
    size_t n8 = 0;
    while (n8 < sizeof b && b[n8] >= 0x20) ++n8;
    size_t n16 = 0;
    while (n16 * 2 + 1 < sizeof b && b[n16 * 2 + 1] == 0 && b[n16 * 2] >= 0x20) ++n16;
    const bool utf8 = n8 >= 2;
    if (!utf8 && n16 < 2) { logf("text: model text is neither UTF-8 nor UTF-16"); return false; }
    uint8_t* text = s.text_mem + 0x100;
    memset(s.text_mem, 0, sizeof s.text_mem);
    if (utf8) {
        memcpy(text, name.data(), std::min<size_t>(name.size(), 0x3FF));
    } else {
        // UTF-8 to UTF-16 (code points above U+FFFF as surrogate pairs).
        size_t o = 0;
        for (size_t i = 0; i < name.size() && o + 4 < 0x600;) {
            uint32_t c = (unsigned char)name[i];
            int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
            c &= extra == 3 ? 0x07 : extra == 2 ? 0x0F : extra == 1 ? 0x1F : 0x7F;
            ++i;
            for (; extra > 0 && i < name.size(); --extra, ++i) c = c << 6 | ((unsigned char)name[i] & 0x3F);
            if (c >= 0x10000) {
                c -= 0x10000;
                const uint16_t hi = (uint16_t)(0xD800 + (c >> 10)), lo = (uint16_t)(0xDC00 + (c & 0x3FF));
                memcpy(text + o, &hi, 2); memcpy(text + o + 2, &lo, 2); o += 4;
            } else {
                const uint16_t u = (uint16_t)c;
                memcpy(text + o, &u, 2); o += 2;
            }
        }
    }
    const uint64_t fake[2] = {obj[0], (uint64_t)(uintptr_t)text};
    memcpy(s.text_mem, fake, sizeof fake);
    s.text = s.text_mem;
    logf("text: label %08X now reads \"%s\" (%s)", s.wheel.hash, name.c_str(), utf8 ? "UTF-8" : "UTF-16");
    return true;
}

// ---- state ----
std::string g_dir;
bool g_sound_all = false;
int g_sound_tries = 30;
double g_sound_retry = 0.0;
int g_text_state = 0;          // 0 = not started, 1 = waiting for the model, 2 = settled
int g_text_tries = 0;
int g_wheel_fails = 0;
double g_wheel_retry = 0.0;
double g_distinct_wait = 0.0;

// A station plays your music in place of a hidden song of the game's. When that song ends the game leaves
// 0.3 to 0.8 s without sound, so it never ends: it is taken back in a quiet moment (upstream hold_hidden_song).
void hold_hidden_song(const vise::game::NativeInvoker& inv, Station& s, double dt)
{
    constexpr float kBackTo = 10.f;
    if (!s.live || (s.hold_wait -= dt) > 0.0) return;
    s.hold_wait = 0.05;
    const float done = s.len - s.left;
    if (s.len < 60.f || s.left <= 0.f || done < 30.f) return;
    if (s.left > 4.f && s.audio->feed_ahead() > (s.left > 60.f ? 0.02f : s.left > 30.f ? 0.15f : s.left > 12.f ? 0.35f : 0.5f)) return;
    inv.call<bool>(N::AUDIO::_SKIP_RADIO_STATION_FORWARD, s.wheel.hash, kBackTo - done);
    s.audio->song_sent();
    s.hold_wait = 10.0;
}

// ---- the slow parts, off the game's thread ----
// The fingerprints and the stations' pictures are read while the game starts. Read in on_tick they froze the first
// second of the world for a quarter of a second.
std::jthread g_prepare;                    // joins itself, also when the game ends without a shutdown call
std::atomic<bool> g_prepared{false};       // set last: what prepare() filled may be read

void prepare(std::stop_token stop)
{
    fm::port_preload_index((g_dir + "/custom-index.lsix").c_str(), 0);
    fm::port_preload_index((g_dir + "/dj-index.lsix").c_str(), 1);
    for (int k = 0, n = g_n.load(); k < n && !stop.stop_requested(); ++k) {
        Station& s = g_st[k];
        if (s.picture_state == 0 && !fm::logo_load_rgba(s.logo, s.picture, s.picture_error)) s.picture.clear();
    }
    g_prepared.store(true, std::memory_order_release);
}

// The two lookups the wheel's names and stations need. VISE stops the game's other threads for each, up to 0.1 s:
// done at start, before there is anything to see. One that cannot be placed yet is tried once more at the first tick.
bool g_lookup_settled = false;

void place_lookup_hooks()
{
    vise_handle_t h{};
    if (!g_meta_orig) {
        const vise_status_t m = g_host.register_hook<MetaLookupFn>(kMetaLookupRva, &meta_detour, &g_meta_orig, &h, std::span<const uint8_t>(kMetaPrologue));
        logf("meta: station lookup hook: %s", vise_status_name(m));
    }
    if (!g_dict_orig) {
        const vise_status_t t = g_host.register_hook<DictLookupFn>(kDictLookupRva, &dict_detour, &g_dict_orig, &h, std::span<const uint8_t>(kDictPrologue));
        logf("text: label lookup hook: %s", vise_status_name(t));
        if (t == VISE_OK) g_text_state = 1;
    }
}

void VISE_CALL on_tick(void*, double dt)
{
    const vise::game::NativeInvoker inv(g_host);
    const int n = g_n.load();

    // The stations' names: text objects of our own, modelled on a real station's.
    if (!g_lookup_settled) {
        g_lookup_settled = true;
        if (!g_meta_orig || !g_dict_orig) place_lookup_hooks();
        if (g_text_state == 0) g_text_state = 2;   // no names of our own: borrowed ones
    }
    if (g_text_state == 1) {
        (void)inv.call<bool>(N::HUD::DOES_TEXT_LABEL_EXIST, kTemplateLabel);   // makes the game look the model up
        if (g_text_template.load()) {
            for (int k = 0; k < n; ++k) {
                Station& s = g_st[k];
                if (!build_name(s)) continue;
                const bool ok = inv.call<bool>(N::HUD::DOES_TEXT_LABEL_EXIST, s.wheel.hash);
                if (ok) s.wheel.label = s.wheel.hash;
                else { s.text = nullptr; logf("text: label %08X does not resolve; \"%s\" keeps a borrowed name", s.wheel.hash, s.name.c_str()); }
            }
            g_text_state = 2;
        } else if (++g_text_tries > 600) {
            logf("text: the model label was never looked up; the stations show a borrowed name");
            g_text_state = 2;
        }
    }

    // The game's sound decoder: one set of hooks per station, at start or once a second until the game has it.
    const bool prepared = g_prepared.load(std::memory_order_acquire);
    if (prepared && !g_sound_all && g_sound_tries > 0 && (g_sound_retry -= dt) <= 0.0) {
        g_sound_retry = 1.0;
        --g_sound_tries;
        const std::wstring index(g_dir.begin(), g_dir.end());   // the folder's path is kept as bytes
        bool all = true;
        for (int k = 0; k < n; ++k) {
            Station& s = g_st[k];
            if (!s.sound) {
                s.sound = s.audio->install(&logf, index + L"/custom-index.lsix");
                if (s.sound) s.audio->feed_set_boost_db(g_cfg.boost_db);
            }
            all = all && s.sound;
        }
        g_sound_all = all;
        if (!all && g_sound_tries == 0) logf("game-sound: gave up; stations without it would be silent and are not added");
    }

    // Pictures of the stations after the first: handed to VISE before the stations go on the wheel.
    bool pictures_settled = prepared;
    for (int k = 0; k < n && prepared; ++k) {
        Station& s = g_st[k];
        if (s.picture_state != 0) continue;
        if (s.picture.empty()) {
            logf("pictures: %s: %s", s.logo.c_str(), s.picture_error.c_str());
            s.picture_state = 1;
            continue;
        }
        uint64_t key = 0;
        const fm::PictureResult r = fm::picture_upload(&logf, "custom_radio_logo_" + std::to_string(k + 1), s.logo, s.picture, &key);
        if (r == fm::PictureResult::Ok) { s.wheel.logo = key; s.picture_state = 1; }
        else if (r == fm::PictureResult::Failed || ++s.picture_tries > 1200) {
            if (r != fm::PictureResult::Failed) logf("pictures: VISE never took %s; \"%s\" shows a stock logo", s.logo.c_str(), s.name.c_str());
            s.picture_state = 1;
        } else pictures_settled = false;
        if (s.picture_state == 1) std::vector<uint8_t>().swap(s.picture);
    }

    // The radio wheel: add the stations once names, sound and pictures are settled.
    if (g_text_state == 2 && pictures_settled && g_wheel_fails < 10 && (g_wheel_retry -= dt) <= 0.0) {
        g_wheel_retry = 2.0;
        for (int k = 0; k < n; ++k) {
            Station& s = g_st[k];
            if (!s.sound) continue;
            fm::wheel_keep(s.wheel);
            if (fm::wheel_on_wheel(s.wheel)) continue;
            if (fm::wheel_add(&logf, s.wheel)) {
                s.settings = fm::wheel_settings(s.wheel);
            } else {
                if (fm::find_game_base() && ++g_wheel_fails == 10) logf("wheel: gave up adding stations");
                break;   // in order: the next one waits for this one
            }
        }
    }

    // What the game plays: the stock stations' song lengths (by which game_audio.cpp tells a station's hidden
    // song from theirs), then each of our stations' own.
    float lens[32] = {};
    const size_t stock = std::min<size_t>(g_st[0].audio->station_count(), 32);
    for (size_t i = 0; i < stock; ++i) lens[i] = inv.call<float>(N::AUDIO::_GET_CURRENT_TRACK_DURATION, g_st[0].audio->station_hash(i));
    const unsigned long long now = GetTickCount64();
    for (int k = 0; k < n; ++k) {
        Station& s = g_st[k];
        if (!s.sound) continue;
        s.len = inv.call<float>(N::AUDIO::_GET_CURRENT_TRACK_DURATION, s.wheel.hash);
        s.left = inv.call<float>(N::AUDIO::_GET_CURRENT_TRACK_TIME_REMAINING, s.wheel.hash);
        s.audio->set_lengths(s.len, lens, stock);
        s.audio->set_custom_left(s.left);
        // Heard: the game is decoding this station's hidden song right now. (The game's answers about the
        // player's vehicle and its station come back empty under nativ64, so the stream itself is the sign.)
        const bool live = s.audio->custom_heard(1500);
        if (live != s.live) logf("radio: \"%s\" %s", s.name.c_str(), live ? "plays" : "stopped");
        s.live = live;
        s.audio->set_custom_playing(live);
        s.player.set_active(live);
        hold_hidden_song(inv, s, dt);
    }

    // Two of our stations must not sit on the same hidden song (their streams could not be told apart):
    // the one that is not heard is sent on to its next song.
    if ((g_distinct_wait -= dt) <= 0.0) {
        g_distinct_wait = 1.0;
        for (int a = 0; a < n; ++a)
            for (int b = a + 1; b < n; ++b) {
                Station& x = g_st[a];
                Station& y = g_st[b];
                if (!x.sound || !y.sound || x.len <= 0 || std::fabs(x.len - y.len) > 0.3f) continue;
                Station& move = y.live && !x.live ? x : y;
                if (move.live || move.left < 3.f) continue;
                inv.call<bool>(N::AUDIO::_SKIP_RADIO_STATION_FORWARD, move.wheel.hash, move.left - 1.0f);
                logf("radio: \"%s\" and \"%s\" were on the same hidden song (%.1f s); \"%s\" moves on", x.name.c_str(), y.name.c_str(),
                     x.len, move.name.c_str());
                g_distinct_wait = 4.0;
            }
    }

    static unsigned long long s_stats = 0;
    if (now - s_stats > 60000) {
        s_stats = now;
        for (int k = 0; k < n; ++k) {
            if (!g_st[k].live) continue;
            long long replaced = 0, missed = 0;
            g_st[k].audio->stats(&replaced, &missed);
            logf("game-sound: \"%s\": %lld packets carried your music, %lld of the hidden song went through unchanged",
                 g_st[k].name.c_str(), replaced, missed);
        }
    }
}

void VISE_CALL on_key(void*, uint32_t vk, int32_t down, uint32_t mods)
{
    if (!down || (mods & VISE_KEY_MOD_REPEAT)) return;
    const bool next = (int)vk == g_cfg.next_key, prev = (int)vk == g_cfg.prev_key;
    if (!next && !prev) return;
    for (int k = 0, n = g_n.load(); k < n; ++k)
        if (g_st[k].live) { if (next) g_st[k].player.next(); else g_st[k].player.previous(); }
}

std::string data_dir()
{
    std::string base;
    if (const char* x = getenv("XDG_DATA_HOME"); x && *x) base = x;
    else if (const char* h = getenv("HOME")) base = std::string(h) + "/.local/share";
    else base = "/tmp";
    return base + "/nativ64-custom-radio";
}

} // namespace

VISE_PLUGIN_ENTRY(const vise_host_api_v1* host, vise_plugin_info_v1* info)
{
    if (!host || !info) return VISE_ERR_INVALID_ARG;
    info->size = sizeof(*info);
    info->abi_major = VISE_ABI_MAJOR;
    info->abi_minor = VISE_ABI_MINOR;
    info->name = {"custom-radio", 12};
    info->version = {kVersion, strlen(kVersion)};
    info->author = {"nativ64 port of GTA6 Custom Radio", 33};
    if (!vise_host_compatible(host)) return VISE_ERR_ABI_MISMATCH;
    g_host = vise::Host(host);

    g_dir = data_dir();
    std::error_code ec;
    fs::create_directories(g_dir, ec);
    fs::rename(g_dir + "/radio.log", g_dir + "/radio.log.1", ec);
    g_log = fopen((g_dir + "/radio.log").c_str(), "w");
    logf("custom-radio %s for nativ64 (VISE ABI %u.%u), folder %s", kVersion, host->abi_major, host->abi_minor, g_dir.c_str());

    vise_target_image_info_v1 img{};
    img.size = sizeof img;
    if (g_host.target_image(&img) != VISE_OK || !img.base_address) {
        logf("the host does not say where the game is; nothing done");
        return VISE_ERR_NOT_SUPPORTED;
    }
    fm::port_set_game_base(reinterpret_cast<uint8_t*>((uintptr_t)img.base_address));
    logf("game image at %llx (%llu MB)", (unsigned long long)img.base_address, (unsigned long long)(img.image_size >> 20));

    load_config(g_dir);
    fs::create_directories(g_cfg.music, ec);
    logf("settings: shuffle %d, volume %d%%, boost %.1f dB", g_cfg.shuffle, g_cfg.volume, g_cfg.boost_db);
    find_stations(g_dir);
    place_lookup_hooks();
    g_prepare = std::jthread(&prepare);

    vise_handle_t h{};
    const vise_status_t tick = g_host.register_tick(&on_tick, nullptr, &h);
    if (tick != VISE_OK) {
        logf("cannot register the tick: %s", vise_status_name(tick));
        g_prepare = {};
        return tick;
    }
    if (host->register_key) logf("keys: %s", vise_status_name(host->register_key(host->ctx, &on_key, nullptr, &h)));
    for (int k = 0, n = g_n.load(); k < n; ++k)
        g_st[k].player.start(&logf, g_st[k].audio, g_st[k].name, g_st[k].music, g_cfg.shuffle, g_cfg.volume / 100.0f);
    return VISE_OK;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1*)
{
    g_prepare = {};
    for (int k = 0, n = g_n.load(); k < n; ++k) g_st[k].player.stop();
    fm::logo_stop();
    // The stations' decoder hooks are chained: taken out in the reverse order they went in.
    for (int k = g_n.load() - 1; k >= 0; --k)
        if (g_st[k].sound) g_st[k].audio->uninstall();
    logf("stopped");
    std::lock_guard<std::mutex> lk(g_log_mu);
    if (g_log) { fclose(g_log); g_log = nullptr; }
}
