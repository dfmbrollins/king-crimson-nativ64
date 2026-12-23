// Pictures handed to VISE's game UI (vise_gameui_api_v1::picture_rgba): each gets an asset key the radio
// wheel can show as a station's logo. Script thread only (the plugin's tick).
#pragma once
#include "radio_engine.hpp"

#include <cstdint>
#include <string>

namespace fm {

enum class PictureResult { Ok, Retry, Failed };
// Uploads the 256x256 picture made from `path` under `name`. Retry: VISE is not ready for it yet.
PictureResult picture_upload(LogFn log, const std::string& name, const std::string& path, uint64_t* out_key);

} // namespace fm
