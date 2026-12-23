// The music: one worker thread that decodes the songs of a folder and hands them to game_audio.cpp.
#pragma once
#include "audio_api.hpp"
#include "radio_engine.hpp"

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace fm {

class Player {
public:
    void start(LogFn log, const AudioApi* audio, std::string tag, std::string music_dir, bool shuffle, float volume);
    void stop();
    void set_active(bool on) { active_ = on; }   // Custom is heard: the music moves on
    void next() { cmd_ = 1; }
    void previous() { cmd_ = -1; }
    std::string title() const { std::lock_guard<std::mutex> lk(mu_); return title_; }
    unsigned title_seq() const { return seq_.load(); }
    size_t songs() const { return count_.load(); }

private:
    void worker();
    LogFn log_ = nullptr;
    const AudioApi* audio_ = nullptr;
    std::string tag_;             // the station's name, for the log
    std::string dir_;
    bool shuffle_ = true;
    float volume_ = 1.0f;
    std::thread thread_;
    std::atomic<bool> quit_{false}, active_{false};
    std::atomic<int> cmd_{0};
    std::atomic<unsigned> seq_{0};
    std::atomic<size_t> count_{0};
    mutable std::mutex mu_;
    std::string title_;
};

} // namespace fm
