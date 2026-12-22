#include <cmath>
#include <doctest/doctest.h>

#include "ohop/pq.hpp"

using namespace ohop;

TEST_CASE("PQ: known code values and exact round trip") {
  CHECK(hdr10::pq_inverse_eotf(0) < 1e-6);  // the PQ curve has a non-zero code at 0 nits (7e-7): c1^m2
  CHECK(hdr10::pq_inverse_eotf(10000) == doctest::Approx(1.0).epsilon(1e-12));
  CHECK(hdr10::pq_inverse_eotf(100) == doctest::Approx(0.5081).epsilon(2e-3));    // ST 2084: 100 nits ~ 0.508
  CHECK(hdr10::pq_inverse_eotf(1000) == doctest::Approx(0.7518).epsilon(2e-3));   // 1000 nits ~ 0.752
  for (const double n : {0.01, 0.2, 5.0, 203.0, 1500.0, 9000.0}) CHECK(hdr10::pq_eotf(hdr10::pq_inverse_eotf(n)) == doctest::Approx(n).epsilon(1e-9));
}

TEST_CASE("BT.709 -> BT.2020: white stays white, rows sum to 1") {
  const Vec3 w = hdr10::bt709_to_bt2020({1, 1, 1});
  CHECK(w.x == doctest::Approx(1.0).epsilon(2e-4));
  CHECK(w.y == doctest::Approx(1.0).epsilon(2e-4));
  CHECK(w.z == doctest::Approx(1.0).epsilon(2e-4));
}

// ---- the HDR window (tone-map mode 2): scene-linear -> BT.2020 nits -> shoulder to the display peak -> UI composited -> PQ ----------------------

TEST_CASE("HDR window: shoulder is the identity below the knee, C1 there, monotonic, below the peak") {
  const double peak = 1000.0, knee = hdr10::kShoulderKnee * peak;
  for (const double n : {0.0, 1.0, 203.0, 500.0, knee}) CHECK(hdr10::shoulder(n, peak) == n);  // exactly: midtones untouched
  const double h = 1e-3;
  CHECK((hdr10::shoulder(knee + h, peak) - hdr10::shoulder(knee, peak)) / h == doctest::Approx(1.0).epsilon(1e-3));  // slope 1 on both sides
  double prev = 0;
  for (double n = 0; n < 1e6; n = n * 1.3 + 1) {
    const double s = hdr10::shoulder(n, peak);
    CHECK(s >= prev);
    CHECK(s < peak);
    prev = s;
  }
  CHECK(hdr10::shoulder(10 * peak, peak) > 0.99 * peak);
}

TEST_CASE("HDR window: paper white lands on the BT.2408 reference level (203 nits = 58 % PQ)") {
  const Vec3 c = hdr10::window_encode({1, 1, 1}, 203.0, 1000.0);
  CHECK(c.x == doctest::Approx(0.58).epsilon(0.01));  // ITU-R BT.2408: HDR reference white 203 cd/m2 at 58 % of the PQ signal
  CHECK(c.y == doctest::Approx(c.x).epsilon(1e-3));
  CHECK(c.z == doctest::Approx(c.x).epsilon(1e-3));
  // below the knee the window and the video encodings agree (the video one has no shoulder)
  for (const double v : {0.01, 0.4, 1.0, 3.0}) CHECK(hdr10::window_encode({v, 0.5 * v, 0.2 * v}, 203.0, 1000.0).x == doctest::Approx(hdr10::encode({v, 0.5 * v, 0.2 * v}, 203.0).x).epsilon(1e-12));
}

TEST_CASE("HDR window: the UI is composited in linear light at its own white") {
  const Vec3 scene{0.3, 0.6, 2.0};
  const hdr10::Ui none{0, 0, 0, 0};
  const Vec3 bare = hdr10::window_encode(scene, 203.0, 1000.0);
  const Vec3 under = hdr10::window_encode(scene, 203.0, 1000.0, none, 180.0);
  CHECK(under.x == bare.x);  // alpha 0 changes nothing, bit for bit
  CHECK(under.z == bare.z);
  const Vec3 white = hdr10::window_encode(scene, 203.0, 1000.0, hdr10::Ui{255, 255, 255, 255}, 180.0);
  CHECK(hdr10::pq_eotf(white.x) == doctest::Approx(180.0).epsilon(1e-6));  // opaque white = the UI white in nits, whatever is under it
  // half-covered grey (premultiplied 64 of 128): mix of the scene and the un-premultiplied colour in nits
  const hdr10::Ui half{64, 64, 64, 128};
  const double a = 128 / 255.0, ui_lin = hdr10::srgb_to_linear((64 / 255.0) / a) * 180.0;
  const double scene_g = hdr10::shoulder(hdr10::bt709_to_bt2020(scene).y * 203.0, 1000.0);
  CHECK(hdr10::pq_eotf(hdr10::window_encode(scene, 203.0, 1000.0, half, 180.0).y) == doctest::Approx(a * ui_lin + (1 - a) * scene_g).epsilon(1e-9));
}

TEST_CASE("HDR window: a screenshot decodes back to the SDR picture of the same scene") {
  // 10-bit PQ (A2B10G10R10) -> sRGB preview for PNG screenshots: within the SDR range it matches what the SDR tone-map would show
  for (const double v : {0.0, 0.02, 0.18, 0.5, 0.9, 1.0, 1.8, 3.0}) {
    const Vec3 code = hdr10::window_encode({v, v, v}, 203.0, 1000.0);
    const uint32_t q = uint32_t(std::lround(code.x * 1023.0));
    const uint32_t packed = q | (q << 10) | (q << 20) | (3u << 30);
    const auto px = hdr10::preview_srgb8(packed, 203.0);
    const int want = int(std::lround(255.0 * hdr10::linear_to_srgb(hdr10::sdr_rolloff(v))));
    CHECK(std::abs(int(px[0]) - want) <= 2);  // 10-bit quantisation of PQ is ~0.25 % in luminance at these levels
    CHECK(px[0] == px[1]);
    CHECK(px[1] == px[2]);
  }
}
