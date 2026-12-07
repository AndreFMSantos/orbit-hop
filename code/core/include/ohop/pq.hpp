#pragma once
// HDR10 encoding: BT.709 linear -> BT.2020 linear, nits, SMPTE ST 2084 (PQ) inverse EOTF. CPU reference for the tone-map shader.
#include <algorithm>
#include <cmath>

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

}  // namespace ohop::hdr10
