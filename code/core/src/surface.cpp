#include "ohop/surface.hpp"

#include <array>
#include <cmath>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#include <stb_image.h>

#include "ohop/half.hpp"

namespace ohop::surface {

namespace {
const std::array<float, 256>& srgb_lut() {
  static const std::array<float, 256> lut = [] {
    std::array<float, 256> l{};
    for (int i = 0; i < 256; ++i) {
      const double c = i / 255.0;
      l[size_t(i)] = float(c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4));
    }
    return l;
  }();
  return lut;
}
}  // namespace

Loaded from_rgb8(const unsigned char* rgb, int w, int h, int max_width) {
  int f = 1;
  while (max_width > 0 && w / f > max_width && h / f >= 2) f *= 2;
  Loaded out;
  out.map.w = w / f;
  out.map.h = h / f;
  out.map.rgb.resize(size_t(out.map.w) * size_t(out.map.h) * 3);
  const auto& lut = srgb_lut();
  double luma = 0;
  for (int y = 0; y < out.map.h; ++y) {
    for (int x = 0; x < out.map.w; ++x) {
      double acc[3] = {0, 0, 0};
      for (int dy = 0; dy < f; ++dy)
        for (int dx = 0; dx < f; ++dx) {
          const unsigned char* p = rgb + (size_t(y * f + dy) * size_t(w) + size_t(x * f + dx)) * 3;
          for (int c = 0; c < 3; ++c) acc[c] += double(lut[p[c]]);
        }
      const double inv = 1.0 / (double(f) * double(f));
      const size_t o = (size_t(y) * size_t(out.map.w) + size_t(x)) * 3;
      for (int c = 0; c < 3; ++c) out.map.rgb[o + size_t(c)] = float_to_half(float(acc[c] * inv));
      luma += (0.2126 * acc[0] + 0.7152 * acc[1] + 0.0722 * acc[2]) * inv;
    }
  }
  out.mean_luma = std::max(1e-6, luma / (double(out.map.w) * double(out.map.h)));
  return out;
}

bool load(const std::string& path, int max_width, Loaded& out, std::string* err) {
  int w = 0, h = 0, n = 0;
  unsigned char* px = stbi_load(path.c_str(), &w, &h, &n, 3);
  if (!px) {
    if (err) *err = std::string("cannot decode ") + path + ": " + stbi_failure_reason();
    return false;
  }
  out = from_rgb8(px, w, h, max_width);
  stbi_image_free(px);
  return true;
}

LoadedSrgb srgb_from_rgb8(const unsigned char* rgb, int w, int h, int max_width) {
  int f = 1;
  while (max_width > 0 && w / f > max_width && h / f >= 2) f *= 2;
  LoadedSrgb out;
  out.map.w = w / f;
  out.map.h = h / f;
  const size_t n = size_t(out.map.w) * size_t(out.map.h);
  out.map.rgba.resize(n * 4);
  const auto& lut = srgb_lut();
  double luma = 0;
  if (f == 1) {
    for (size_t i = 0; i < n; ++i) {
      const uint8_t r = rgb[3 * i], g = rgb[3 * i + 1], b = rgb[3 * i + 2];
      out.map.rgba[4 * i] = r;
      out.map.rgba[4 * i + 1] = g;
      out.map.rgba[4 * i + 2] = b;
      out.map.rgba[4 * i + 3] = 255;
      luma += 0.2126 * lut[r] + 0.7152 * lut[g] + 0.0722 * lut[b];
    }
  } else {
    auto to_srgb8 = [](double v) -> uint8_t {
      const double c = v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(std::max(0.0, v), 1.0 / 2.4) - 0.055;
      return uint8_t(std::clamp(std::lround(c * 255.0), 0L, 255L));
    };
    const double inv = 1.0 / (double(f) * double(f));
    for (int y = 0; y < out.map.h; ++y) {
      for (int x = 0; x < out.map.w; ++x) {
        double acc[3] = {0, 0, 0};
        for (int dy = 0; dy < f; ++dy)
          for (int dx = 0; dx < f; ++dx) {
            const unsigned char* p = rgb + (size_t(y * f + dy) * size_t(w) + size_t(x * f + dx)) * 3;
            for (int c = 0; c < 3; ++c) acc[c] += double(lut[p[c]]);
          }
        const size_t o = (size_t(y) * size_t(out.map.w) + size_t(x)) * 4;
        for (int c = 0; c < 3; ++c) out.map.rgba[o + size_t(c)] = to_srgb8(acc[c] * inv);
        out.map.rgba[o + 3] = 255;
        luma += (0.2126 * acc[0] + 0.7152 * acc[1] + 0.0722 * acc[2]) * inv;
      }
    }
  }
  out.mean_luma = std::max(1e-6, luma / double(n));
  return out;
}

bool load_srgb(const std::string& path, int max_width, LoadedSrgb& out, std::string* err) {
  int w = 0, h = 0, n = 0;
  unsigned char* px = stbi_load(path.c_str(), &w, &h, &n, 3);
  if (!px) {
    if (err) *err = std::string("cannot decode ") + path + ": " + stbi_failure_reason();
    return false;
  }
  out = srgb_from_rgb8(px, w, h, max_width);
  stbi_image_free(px);
  return true;
}

bool load_srgb_tiles(const std::string& path, int cols, int rows, LoadedSrgbTiles& out, std::string* err) {
  if (cols <= 0 || rows <= 0) return false;
  int w = 0, h = 0, n = 0;
  unsigned char* px = stbi_load(path.c_str(), &w, &h, &n, 3);
  if (!px) {
    if (err) *err = std::string("cannot decode ") + path + ": " + stbi_failure_reason();
    return false;
  }
  if (w % cols != 0 || h % rows != 0) {
    stbi_image_free(px);
    if (err) *err = "image dimensions not divisible by tile grid";
    return false;
  }
  out = LoadedSrgbTiles{};
  out.cols = cols;
  out.rows = rows;
  out.full_w = w;
  out.full_h = h;
  out.tile_w = w / cols;
  out.tile_h = h / rows;
  out.tiles.resize(size_t(cols) * size_t(rows));
  const auto& lut = srgb_lut();
  double luma = 0;
  for (int ty = 0; ty < rows; ++ty) {
    for (int tx = 0; tx < cols; ++tx) {
      SrgbMap& tile = out.tiles[size_t(ty) * size_t(cols) + size_t(tx)];
      tile.w = out.tile_w;
      tile.h = out.tile_h;
      tile.rgba.resize(size_t(out.tile_w) * size_t(out.tile_h) * 4);
      const int x0 = tx * out.tile_w;
      const int y0 = ty * out.tile_h;
      for (int y = 0; y < out.tile_h; ++y) {
        const unsigned char* src = px + (size_t(y0 + y) * size_t(w) + size_t(x0)) * 3;
        uint8_t* dst = tile.rgba.data() + size_t(y) * size_t(out.tile_w) * 4;
        for (int x = 0; x < out.tile_w; ++x) {
          const uint8_t r = src[3 * x], g = src[3 * x + 1], b = src[3 * x + 2];
          dst[4 * x] = r;
          dst[4 * x + 1] = g;
          dst[4 * x + 2] = b;
          dst[4 * x + 3] = 255;
          luma += 0.2126 * lut[r] + 0.7152 * lut[g] + 0.0722 * lut[b];
        }
      }
    }
  }
  out.mean_luma = std::max(1e-6, luma / (double(w) * double(h)));
  stbi_image_free(px);
  return true;
}

bool load_srgb_tile_files(const std::vector<std::string>& paths, int cols, int rows, LoadedSrgbTiles& out, std::string* err) {
  if (cols <= 0 || rows <= 0 || int(paths.size()) != cols * rows) return false;
  out = LoadedSrgbTiles{};
  out.cols = cols;
  out.rows = rows;
  out.tiles.resize(paths.size());
  const auto& lut = srgb_lut();
  double luma = 0;
  for (size_t i = 0; i < paths.size(); ++i) {
    int w = 0, h = 0, n = 0;
    unsigned char* px = stbi_load(paths[i].c_str(), &w, &h, &n, 3);
    if (!px) {
      if (err) *err = std::string("cannot decode ") + paths[i] + ": " + stbi_failure_reason();
      return false;
    }
    if (i == 0) {
      out.tile_w = w;
      out.tile_h = h;
      out.full_w = w * cols;
      out.full_h = h * rows;
    } else if (w != out.tile_w || h != out.tile_h) {
      stbi_image_free(px);
      if (err) *err = "tile dimensions mismatch";
      return false;
    }
    SrgbMap& tile = out.tiles[i];
    tile.w = w;
    tile.h = h;
    const size_t np = size_t(w) * size_t(h);
    tile.rgba.resize(np * 4);
    for (size_t p = 0; p < np; ++p) {
      const uint8_t r = px[3 * p], g = px[3 * p + 1], b = px[3 * p + 2];
      tile.rgba[4 * p] = r;
      tile.rgba[4 * p + 1] = g;
      tile.rgba[4 * p + 2] = b;
      tile.rgba[4 * p + 3] = 255;
      luma += 0.2126 * lut[r] + 0.7152 * lut[g] + 0.0722 * lut[b];
    }
    stbi_image_free(px);
  }
  out.mean_luma = std::max(1e-6, luma / (double(out.full_w) * double(out.full_h)));
  return true;
}

}  // namespace ohop::surface
