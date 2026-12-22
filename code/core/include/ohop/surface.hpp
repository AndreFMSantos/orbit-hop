#pragma once
// Surface (albedo) textures: an 8-bit sRGB equirectangular image -> linear half-float RGB (for context array) or packed RGBA8 sRGB (for primary
// body surface, clouds and city lights). Optionally box-downsampled in linear light to a maximum width.
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "skymap.hpp"

namespace ohop::surface {

// File name (under data/textures, see tools/fetch_textures.sh) of the equirectangular map of each body, nullptr when it has none.
// Longitude -180..180 east positive, 0 at the centre, north up. Planets: Solar System Scope (CC BY 4.0); Pluto, Charon and the moons: USGS Astropedia
// mosaics converted by tools/make_textures.py (public domain, NASA/USGS), see data/textures/CREDITS.md.
inline const char* texture_file(std::string_view body) {
  if (body == "sun") return "8k_sun.jpg";
  if (body == "mercury") return "8k_mercury.jpg";
  if (body == "venus") return "4k_venus_atmosphere.jpg";
  if (body == "earth") return "8k_earth_daymap.jpg";
  if (body == "moon") return "8k_moon.jpg";
  if (body == "mars") return "8k_mars.jpg";
  if (body == "jupiter") return "8k_jupiter.jpg";
  if (body == "saturn") return "8k_saturn.jpg";
  if (body == "uranus") return "2k_uranus.jpg";
  if (body == "neptune") return "2k_neptune.jpg";
  if (body == "pluto") return "4k_pluto.jpg";
  if (body == "io") return "4k_io.jpg";
  if (body == "europa") return "4k_europa.jpg";
  if (body == "ganymede") return "4k_ganymede.jpg";
  if (body == "callisto") return "4k_callisto.jpg";
  if (body == "titan") return "4k_titan.jpg";
  if (body == "triton") return "4k_triton.jpg";
  if (body == "charon") return "4k_charon.jpg";
  if (body == "phobos") return "4k_phobos.jpg";
  if (body == "mimas") return "4k_mimas.jpg";
  if (body == "enceladus") return "4k_enceladus.jpg";
  if (body == "tethys") return "4k_tethys.jpg";
  if (body == "dione") return "4k_dione.jpg";
  if (body == "rhea") return "4k_rhea.jpg";
  if (body == "iapetus") return "4k_iapetus.jpg";
  return nullptr;
}

struct Loaded {
  sky::Skymap map;
  double mean_luma = 1;  // mean Rec.709 luminance of the linear texture (the shader rescales so that the mean equals the body's albedo)
};

struct SrgbMap {
  int w = 0, h = 0;
  std::vector<uint8_t> rgba;  // w * h * 4, sRGB RGBA8 (alpha = 255)
};

struct LoadedSrgb {
  SrgbMap map;
  double mean_luma = 1;
};

struct LoadedSrgbTiles {
  int cols = 0, rows = 0, tile_w = 0, tile_h = 0, full_w = 0, full_h = 0;
  double mean_luma = 1;
  std::vector<SrgbMap> tiles;  // row-major: ty * cols + tx
};

// JPEG/PNG file. max_width: downsample by integer factors until the width is <= max_width (0 = keep). False + message on failure.
bool load(const std::string& path, int max_width, Loaded& out, std::string* err = nullptr);
bool load_srgb(const std::string& path, int max_width, LoadedSrgb& out, std::string* err = nullptr);
bool load_srgb_tiles(const std::string& path, int cols, int rows, LoadedSrgbTiles& out, std::string* err = nullptr);
bool load_srgb_tile_files(const std::vector<std::string>& paths, int cols, int rows, LoadedSrgbTiles& out, std::string* err = nullptr);

// the same from 8-bit RGB memory (for tests); w*h*3 bytes
Loaded from_rgb8(const unsigned char* rgb, int w, int h, int max_width);
LoadedSrgb srgb_from_rgb8(const unsigned char* rgb, int w, int h, int max_width);

}  // namespace ohop::surface
