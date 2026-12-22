#pragma once
// HDR10 encoding: BT.709 linear -> BT.2020 linear, nits, SMPTE ST 2084 (PQ) inverse EOTF. CPU reference for the tone-map shader.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "vec3.hpp"

namespace ohop::hdr10 {

inline Vec3 bt709_to_bt2020(Vec3 c) {
  return {0.6274 * c.x + 0.3293 * c.y + 0.0433 * c.z, 0.0691 * c.x + 0.9195 * c.y + 0.0114 * c.z, 0.0164 * c.x + 0.0880 * c.y + 0.8956 * c.z};
}

inline double pq_inverse_eotf(double nits) {
  const double m1 = 0.1593017578125, m2 = 78.84375, c1 = 0.8359375, c2 = 18.8515625, c3 = 18.6875;
  const double y = std::clamp(nits / 10000.0, 0.0, 1.0), yp = std::pow(y, m1);
  return std::pow((c1 + c2 * yp) / (1.0 + c3 * yp), m2);
}
inline double pq_eotf(double e) {  // inverse of the above, nits
  const double m1 = 0.1593017578125, m2 = 78.84375, c1 = 0.8359375, c2 = 18.8515625, c3 = 18.6875;
  const double ep = std::pow(std::clamp(e, 0.0, 1.0), 1.0 / m2);
  return 10000.0 * std::pow(std::max(ep - c1, 0.0) / (c2 - c3 * ep), 1.0 / m1);
}

// linear display value (1.0 = paper white) -> PQ code values (0..1) for BT.2020
inline Vec3 encode(Vec3 linear709, double paper_white = 203.0) {
  const Vec3 c = bt709_to_bt2020(linear709);
  return {pq_inverse_eotf(std::max(c.x, 0.0) * paper_white), pq_inverse_eotf(std::max(c.y, 0.0) * paper_white), pq_inverse_eotf(std::max(c.z, 0.0) * paper_white)};
}

// ---- the HDR window (tone-map mode 2, shaders/tonemap.frag): scene-linear BT.709 (1.0 = paper white) -> BT.2020 nits -> a shoulder to the display peak
// -> the UI composited in linear light -> PQ. The video path (encode above, mode 1) has no shoulder and no UI: it keeps the exact radiance up to 10000 nits.

constexpr double kShoulderKnee = 0.75;  // fraction of the display peak where the highlight shoulder starts

// identity up to knee x peak, then k + span t / (span + t): slope 1 at the knee (C1), tends to the peak and never reaches it. Per channel, like the SDR roll-off.
inline double shoulder(double nits, double peak) {
  const double k = kShoulderKnee * peak, span = peak - k;
  if (nits <= k) return nits;
  const double t = nits - k;
  return k + span * t / (span + t);
}

// the SDR tone-map's highlight roll-off (same curve in display units: knee 0.65, asymptote 1)
inline double sdr_rolloff(double x) {
  constexpr double k = 0.65, span = 1.0 - k;
  if (x <= 0.0) return 0.0;
  if (x < k) return x;
  const double t = x - k;
  return k + span * t / (span + t);
}

inline double srgb_to_linear(double e) { e = std::clamp(e, 0.0, 1.0); return e <= 0.04045 ? e / 12.92 : std::pow((e + 0.055) / 1.055, 2.4); }
inline double linear_to_srgb(double c) { c = std::clamp(c, 0.0, 1.0); return c <= 0.0031308 ? 12.92 * c : 1.055 * std::pow(c, 1.0 / 2.4) - 0.055; }

// one UI pixel as ImGui leaves it in a cleared RGBA8 UNORM target: sRGB-encoded colour, premultiplied by its coverage (alpha)
struct Ui { uint8_t r = 0, g = 0, b = 0, a = 0; };

inline Vec3 window_encode(Vec3 linear709, double paper_white, double peak, Ui ui = {}, double ui_white = 203.0) {
  const Vec3 c = bt709_to_bt2020(linear709);
  Vec3 n{shoulder(std::max(c.x, 0.0) * paper_white, peak), shoulder(std::max(c.y, 0.0) * paper_white, peak), shoulder(std::max(c.z, 0.0) * paper_white, peak)};
  if (ui.a > 0) {
    const double a = ui.a / 255.0;
    const Vec3 u = bt709_to_bt2020({srgb_to_linear((ui.r / 255.0) / a) * ui_white, srgb_to_linear((ui.g / 255.0) / a) * ui_white, srgb_to_linear((ui.b / 255.0) / a) * ui_white});
    n = {a * u.x + (1 - a) * n.x, a * u.y + (1 - a) * n.y, a * u.z + (1 - a) * n.z};
  }
  return {pq_inverse_eotf(n.x), pq_inverse_eotf(n.y), pq_inverse_eotf(n.z)};
}

// BT.2020 -> BT.709: the numerical inverse of bt709_to_bt2020 (so a round trip is exact to rounding)
inline Vec3 bt2020_to_bt709(Vec3 c) {
  static const std::array<double, 9> inv = [] {
    const double m[9] = {0.6274, 0.3293, 0.0433, 0.0691, 0.9195, 0.0114, 0.0164, 0.0880, 0.8956};
    const double det = m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]);
    return std::array<double, 9>{(m[4] * m[8] - m[5] * m[7]) / det, (m[2] * m[7] - m[1] * m[8]) / det, (m[1] * m[5] - m[2] * m[4]) / det,
                                 (m[5] * m[6] - m[3] * m[8]) / det, (m[0] * m[8] - m[2] * m[6]) / det, (m[2] * m[3] - m[0] * m[5]) / det,
                                 (m[3] * m[7] - m[4] * m[6]) / det, (m[1] * m[6] - m[0] * m[7]) / det, (m[0] * m[4] - m[1] * m[3]) / det};
  }();
  return {inv[0] * c.x + inv[1] * c.y + inv[2] * c.z, inv[3] * c.x + inv[4] * c.y + inv[5] * c.z, inv[6] * c.x + inv[7] * c.y + inv[8] * c.z};
}

// A2B10G10R10_UNORM (PQ, BT.2020) pixel of the HDR swapchain -> an sRGB preview for PNG screenshots: nits back to scene units of paper white, then the
// SDR tone-map's roll-off. Within the SDR range it is the picture the SDR window would show.
inline std::array<uint8_t, 3> preview_srgb8(uint32_t packed, double paper_white) {
  const Vec3 nits{pq_eotf((packed & 1023u) / 1023.0), pq_eotf(((packed >> 10) & 1023u) / 1023.0), pq_eotf(((packed >> 20) & 1023u) / 1023.0)};
  const Vec3 c = bt2020_to_bt709((1.0 / paper_white) * nits);
  auto q = [](double x) { return uint8_t(std::lround(255.0 * linear_to_srgb(sdr_rolloff(x)))); };
  return {q(c.x), q(c.y), q(c.z)};
}

}  // namespace ohop::hdr10
