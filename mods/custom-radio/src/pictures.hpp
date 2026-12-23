// Pictures handed to VISE's game UI (vise_gameui_api_v1::picture_rgba): each gets an asset key the radio
// wheel can show as a station's logo. Script thread only (the plugin's tick).
#pragma once
#include "radio_engine.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace fm {

enum class PictureResult { Ok, Retry, Failed };
// Uploads `rgba`, the 256x256 picture made from `path` (logo_load_rgba), under `name`. Retry: VISE is not ready for
// it yet. Reads no file: decoding a picture takes several frames, and this runs on the game's thread.
PictureResult picture_upload(LogFn log, const std::string& name, const std::string& path,
                             const std::vector<uint8_t>& rgba, uint64_t* out_key);

} // namespace fm
