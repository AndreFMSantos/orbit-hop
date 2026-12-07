// Texture loading: float -> half conversion (exhaustive round trip), sRGB decoding, linear-light box downsampling, and a PNG written by
// our own encoder read back through stb_image.
#include <cmath>
#include <cstdio>
#include <doctest/doctest.h>
#include <vector>

#include "ohop/half.hpp"
#include "ohop/png.hpp"
#include "ohop/surface.hpp"

using namespace ohop;

TEST_CASE("half: every finite binary16 value survives half -> float -> half, and conversion rounds to nearest") {
  int bad = 0;
  for (uint32_t h = 0; h < 0x10000; ++h) {
    if (((h >> 10) & 0x1F) == 31) continue;  // inf / nan
    if (float_to_half(half_to_float(uint16_t(h))) != h) ++bad;
  }
  CHECK(bad == 0);
  CHECK(float_to_half(1.0f) == 0x3C00);
  CHECK(float_to_half(65504.0f) == 0x7BFF);
  CHECK(float_to_half(1e6f) == 0x7C00);  // overflow -> inf
  // 1 + 2^-11 is exactly half-way between 1 and 1 + 2^-10: ties to even -> 1.0
  CHECK(float_to_half(1.0f + std::ldexp(1.0f, -11)) == 0x3C00);
  CHECK(float_to_half(1.0f + std::ldexp(3.0f, -11)) == 0x3C02);
}

TEST_CASE("sRGB decoding and linear-light downsampling") {
  // 2x2 image: black, white, mid grey (188 = 0.5 linear is ~188), black -> the 1x1 mean in linear light
  const unsigned char px[12] = {0, 0, 0, 255, 255, 255, 188, 188, 188, 0, 0, 0};
  const auto full = surface::from_rgb8(px, 2, 2, 0);
  CHECK(full.map.w == 2);
  CHECK(half_to_float(full.map.rgb[3]) == doctest::Approx(1.0f));
  CHECK(half_to_float(full.map.rgb[6]) == doctest::Approx(0.5029f).epsilon(2e-3));  // sRGB 188 -> 0.503 linear
  const auto half_size = surface::from_rgb8(px, 2, 2, 1);
  CHECK(half_size.map.w == 1);
  CHECK(half_to_float(half_size.map.rgb[0]) == doctest::Approx((1.0 + 0.5029) / 4).epsilon(2e-3));  // linear mean, not the mean of encoded values
  CHECK(half_size.mean_luma == doctest::Approx((1.0 + 0.5029) / 4).epsilon(2e-3));
}

TEST_CASE("PNG written by png.hpp is read back by the stb loader with the same colours") {
  const int w = 8, h = 4;
  std::vector<uint8_t> rgb(size_t(w) * h * 3);
  for (size_t i = 0; i < rgb.size(); ++i) rgb[i] = uint8_t((i * 37) & 0xFF);
  const std::string path = "/tmp/ohop_surface_test.png";
  REQUIRE(png::write_file(path, png::encode_rgb(w, h, rgb)));
  surface::Loaded l;
  std::string err;
  REQUIRE_MESSAGE(surface::load(path, 0, l, &err), err);
  REQUIRE(l.map.w == w);
  REQUIRE(l.map.h == h);
  const auto ref = surface::from_rgb8(rgb.data(), w, h, 0);
  CHECK(l.map.rgb == ref.map.rgb);
  std::remove(path.c_str());
  CHECK_FALSE(surface::load("/nonexistent/file.jpg", 0, l, &err));
}
