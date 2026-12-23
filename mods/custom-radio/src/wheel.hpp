// Stations of our own on the game's radio wheel (GTA VI 1.0.2.1). After upstream's wheel_inject.cpp
// (itself a port of GTA6-FM's PS5 code), for several stations instead of one.
#pragma once
#include "radio_engine.hpp"

#include <cstdint>

namespace fm {

struct WheelStation {
    uint32_t hash = 0;        // the station's name hash (unique)
    uint32_t label = 0;       // text label of its name
    uint64_t logo = 0;        // its logo's asset key; 0 = the logo wheel_default_logo gives
    bool hidden_logo = false; // with logo 0: the hidden template station's logo (whose texture the plugin replaces)
    uint8_t* clone = nullptr; // 0x1000 bytes of ours: the station at +0, its settings at +0x700
    bool built = false;
};

// Adds the station to the wheel (builds its copy of the Back Country station first). True once it is there.
bool wheel_add(LogFn log, WheelStation& s);
bool wheel_on_wheel(const WheelStation& s);
// The station's settings object (what the game resolves its hash to), or null.
void* wheel_settings(const WheelStation& s);
// Our stations carry no genre, so only the player tunes to them: put that back if the game changed it.
void wheel_keep(const WheelStation& s);
// Writes the station's name label and logo into the wheel's table again (after either changed).
void wheel_refresh_ui(LogFn log, const WheelStation& s);

} // namespace fm
