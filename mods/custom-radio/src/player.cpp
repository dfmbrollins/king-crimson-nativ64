#include "player.hpp"

#include <windows.h>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <random>

extern "C" {
#include "dr_flac.h"
#include "dr_mp3.h"
#include "dr_wav.h"
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"
}

namespace fm {
namespace {

namespace fs = std::filesystem;

// One open song: read() gives interleaved 16-bit frames in the song's own channel count.
struct Source {
    unsigned rate = 0, channels = 0;
    virtual ~Source() = default;
    virtual size_t read(int16_t* out, size_t frames) = 0;
};

struct Mp3 : Source {
    drmp3 d{};
    bool ok = false;
    explicit Mp3(const std::string& p) { ok = drmp3_init_file(&d, p.c_str(), nullptr); if (ok) { rate = d.sampleRate; channels = d.channels; } }
    ~Mp3() override { if (ok) drmp3_uninit(&d); }
    size_t read(int16_t* out, size_t n) override { return (size_t)drmp3_read_pcm_frames_s16(&d, n, out); }
};
struct Flac : Source {
    drflac* d = nullptr;
    explicit Flac(const std::string& p) { d = drflac_open_file(p.c_str(), nullptr); if (d) { rate = d->sampleRate; channels = d->channels; } }
    ~Flac() override { if (d) drflac_close(d); }
    size_t read(int16_t* out, size_t n) override { return (size_t)drflac_read_pcm_frames_s16(d, n, out); }
};
struct Wav : Source {
    drwav d{};
    bool ok = false;
    explicit Wav(const std::string& p) { ok = drwav_init_file(&d, p.c_str(), nullptr); if (ok) { rate = d.sampleRate; channels = d.channels; } }
    ~Wav() override { if (ok) drwav_uninit(&d); }
    size_t read(int16_t* out, size_t n) override { return (size_t)drwav_read_pcm_frames_s16(&d, n, out); }
};
struct Ogg : Source {
    stb_vorbis* d = nullptr;
    explicit Ogg(const std::string& p)
    {
        int err = 0;
        d = stb_vorbis_open_filename(p.c_str(), &err, nullptr);
        if (d) { const stb_vorbis_info i = stb_vorbis_get_info(d); rate = i.sample_rate; channels = (unsigned)i.channels; }
    }
    ~Ogg() override { if (d) stb_vorbis_close(d); }
    size_t read(int16_t* out, size_t n) override
    {
        return (size_t)stb_vorbis_get_samples_short_interleaved(d, (int)channels, out, (int)(n * channels));
    }
};

std::string lower_ext(const fs::path& p)
{
    std::string e = p.extension().string();
    for (char& c : e) c = (char)tolower((unsigned char)c);
    return e;
}

std::unique_ptr<Source> open_song(const std::string& path)
{
    const std::string e = lower_ext(path);
    std::unique_ptr<Source> s;
    if (e == ".mp3") s = std::make_unique<Mp3>(path);
    else if (e == ".flac") s = std::make_unique<Flac>(path);
    else if (e == ".wav") s = std::make_unique<Wav>(path);
    else if (e == ".ogg") s = std::make_unique<Ogg>(path);
    if (!s || !s->rate || s->channels < 1 || s->channels > 8) return nullptr;
    return s;
}

std::vector<std::string> scan(const std::string& dir)
{
    std::vector<std::string> out;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(dir, fs::directory_options::follow_directory_symlink |
                                                      fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const std::string e = lower_ext(it->path());
        if (e == ".mp3" || e == ".flac" || e == ".wav" || e == ".ogg") out.push_back(it->path().string());
        if (out.size() >= 20000) break;
    }
    std::sort(out.begin(), out.end());
    return out;
}

} // namespace

void Player::start(LogFn log, const AudioApi* audio, std::string tag, std::string music_dir, bool shuffle, float volume)
{
    log_ = log;
    audio_ = audio;
    tag_ = std::move(tag);
    dir_ = std::move(music_dir);
    shuffle_ = shuffle;
    volume_ = volume;
    quit_ = false;
    thread_ = std::thread([this] { worker(); });
}

void Player::stop()
{
    quit_ = true;
    if (thread_.joinable()) thread_.join();
}

void Player::worker()
{
    std::mt19937 rng(std::random_device{}());
    std::vector<std::string> order;
    size_t at = 0;
    std::unique_ptr<Source> src;
    std::vector<int16_t> in, feed;
    unsigned long long next_scan = 0, pace_clock = 0;
    double pace_ms = 0.0;
    int bad_in_a_row = 0;
    bool said_empty = false;

    auto open_at = [&](size_t i) {
        src.reset();
        if (order.empty()) return;
        at = i % order.size();
        src = open_song(order[at]);
        if (!src) {
            log_("player [%s]: cannot play %s", tag_.c_str(), order[at].c_str());
            ++bad_in_a_row;
            return;
        }
        bad_in_a_row = 0;
        const std::string name = fs::path(order[at]).stem().string();
        { std::lock_guard<std::mutex> lk(mu_); title_ = name; }
        ++seq_;
        log_("player [%s]: %s (%u Hz, %u ch)", tag_.c_str(), name.c_str(), src->rate, src->channels);
    };

    while (!quit_) {
        if (order.empty()) {
            if (GetTickCount64() >= next_scan) {
                next_scan = GetTickCount64() + 5000;
                order = scan(dir_);
                count_ = order.size();
                if (order.empty()) {
                    if (!said_empty) log_("player [%s]: no songs (.mp3 .flac .ogg .wav) in %s yet; looking again every 5 s", tag_.c_str(), dir_.c_str());
                    said_empty = true;
                } else {
                    if (shuffle_) std::shuffle(order.begin(), order.end(), rng);
                    log_("player [%s]: %zu songs in %s", tag_.c_str(), order.size(), dir_.c_str());
                    open_at(0);
                }
            }
            if (order.empty()) { Sleep(100); continue; }
        }
        if (const int c = cmd_.exchange(0)) {
            audio_->feed_flush();
            pace_clock = 0;
            open_at(c > 0 ? at + 1 : at + order.size() - 1);
        }
        if (!src) {
            if (bad_in_a_row >= (int)order.size() || bad_in_a_row >= 50) { Sleep(1000); bad_in_a_row = 0; }
            open_at(at + 1);
            continue;
        }
        if (!active_) { pace_clock = 0; Sleep(20); continue; }

        // Paced by how much of the music the game still has to read (as upstream's radio_engine.cpp does).
        constexpr long long kFeedTarget = 48000LL * 7 / 10;
        const long long depth = audio_->feed_depth();
        if (depth >= 0) {
            pace_clock = 0;
            if (depth >= kFeedTarget) { Sleep(5); continue; }
        } else if (const long long held = audio_->feed_hand_depth(); held >= 0) {
            pace_clock = 0;
            if (held >= kFeedTarget) { Sleep(5); continue; }
        } else {
            const unsigned long long now = GetTickCount64();
            if (!pace_clock) { pace_clock = now; pace_ms = 0.0; }
            if (pace_ms > (double)(now - pace_clock) + 300.0) { Sleep(5); continue; }
        }

        const size_t frames = src->rate / 20;   // 50 ms
        in.resize(frames * src->channels);
        feed.resize(frames * 2);
        size_t got = 0;
        while (got < frames) {
            const size_t r = src->read(in.data() + got * src->channels, frames - got);
            if (r == 0) break;
            got += r;
        }
        if (got == 0) { open_at(at + 1); continue; }
        const unsigned ch = src->channels;
        for (size_t f = 0; f < got; ++f) {
            feed[f * 2] = in[f * ch];
            feed[f * 2 + 1] = in[f * ch + (ch > 1 ? 1 : 0)];
        }
        audio_->feed_push(feed.data(), got, src->rate, volume_);
        if (pace_clock) pace_ms += got * 1000.0 / src->rate;
    }
}

} // namespace fm
