// One copy of upstream's game_audio.cpp per station (each with its own music and its own hooks on the
// game's decoder, chained), reached through a table.
#pragma once
#include "radio_engine.hpp"

#include <cstddef>
#include <cstdint>
#include <string>

namespace fm {

constexpr int kMaxStations = 6;

struct AudioApi {
    bool (*install)(LogFn log, const std::wstring& index_path);
    void (*uninstall)();
    size_t (*station_count)();
    uint32_t (*station_hash)(size_t i);
    void (*set_lengths)(float custom, const float* stations, size_t n);
    void (*set_custom_left)(float seconds);
    void (*feed_push)(const int16_t* stereo, size_t frames, unsigned rate, float gain);
    void (*feed_set_boost_db)(float db);
    void (*feed_flush)();
    long long (*feed_depth)();
    long long (*feed_hand_depth)();
    float (*feed_ahead)();
    void (*song_sent)();
    void (*set_custom_playing)(bool on);
    bool (*custom_heard)(unsigned ms);
    void (*stats)(long long* replaced, long long* missed);
};

// Station k's copy (0 <= k < kMaxStations).
const AudioApi& audio_api(int k);

} // namespace fm
