// The station's own picture on the radio wheel (after upstream's custom_logo.cpp).
#pragma once
#include "radio_engine.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace fm {

// The picture as 256x256 RGBA (centre-cropped to a square, scaled). False on failure (`error` says why).
bool logo_load_rgba(const std::string& image_path, std::vector<uint8_t>& rgba, std::string& error);
// Reads the picture (PNG, JPG, BMP, GIF, TGA), fits it to 256x256 and encodes it as the game stores a
// station logo. Empty on failure (`error` says why).
std::vector<uint8_t> logo_encode(const std::string& image_path, std::string& error);
// Encodes the picture and, on a worker thread, hooks the game's file reads so the borrowed logo's
// texture is read from the picture. False when the picture cannot be used.
bool logo_start(LogFn log, const std::string& image_path);
void logo_stop();

} // namespace fm
