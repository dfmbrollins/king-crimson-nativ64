// What the ported upstream file (gen/game_audio.cpp) needs from this plugin in place of upstream's Windows
// code. It is compiled once per station with -Dfm=fm_sN, so these live in a namespace of their own.
#pragma once
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace fmport {

// The game image's base address, from VISE (null until the plugin has started).
uint8_t* find_game_base();
void port_set_game_base(uint8_t* base);
// [p, p+n) is mapped and readable (and executable, with exec).
bool port_mapped(const void* p, size_t n, bool exec);
// Swaps a pointer in the game's memory, also when its page is read-only.
bool port_swap_pointer(void** slot, void* fn, void** old);
// The fingerprint indexes every station's copy of game_audio.cpp shares: 0 the songs, 1 the DJ's lines.
std::vector<std::pair<uint64_t, uint32_t>>& shared_index(int which);
// Fills shared_index(which) from an .lsix file ahead of game_audio_install, which then does not read it again. For a
// worker thread, before any station's sound is installed. False leaves the index empty: the install reports it.
bool port_preload_index(const char* path, int which);

} // namespace fmport

namespace fm { using namespace fmport; }
