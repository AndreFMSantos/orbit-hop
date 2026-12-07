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

}  // namespace ohop::surface
