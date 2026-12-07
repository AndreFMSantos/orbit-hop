#pragma once
// Eclipses: the fraction of the Sun's disc that an occluding sphere leaves visible from a point. Both are discs on the sky (flat approximation,
// exact to the third order in the angular radii, which are < 0.01 rad for everything in the solar system except a camera skimming a moon).
//   alpha_s: angular radius of the Sun, alpha_o: of the occluder, delta: angular distance between their centres.
#include <algorithm>
#include <cmath>

#include "vec3.hpp"

namespace ohop::eclipse {

// area of the intersection of two discs of radii a and b whose centres are d apart
// area of the part of a disc of radius r on the far side of a straight line at signed distance s from its centre (s > 0: the line misses the centre side)
inline double segment_area(double r, double s) {
  if (s >= r) return 0;
  if (s <= -r) return M_PI * r * r;
  return r * r * std::acos(s / r) - s * std::sqrt(r * r - s * s);
}

inline double overlap_area(double a, double b, double d) {
  if (d >= a + b) return 0;
  if (d <= std::abs(a - b)) return M_PI * std::min(a, b) * std::min(a, b);
  // One disc much larger than the other (an occluder seen from close by, a planet shadowing its rings): the lens formula subtracts huge nearly equal
  // terms and loses everything in float. The big disc's edge is straight on the small disc's scale.
  if (b > 20.0 * a) return segment_area(a, d - b);   // the Sun's disc cut by the occluder's edge, whose centre is d away
  if (a > 20.0 * b) return segment_area(b, d - a);
  const double ca = (d * d + a * a - b * b) / (2 * d * a), cb = (d * d + b * b - a * a) / (2 * d * b);
  const double A = std::acos(std::clamp(ca, -1.0, 1.0)), B = std::acos(std::clamp(cb, -1.0, 1.0));
  return a * a * A + b * b * B - 0.5 * std::sqrt(std::max(0.0, (-d + a + b) * (d + a - b) * (d - a + b) * (d + a + b)));
}

// fraction of the Sun's disc still visible (1 = full sunlight, 0 = total eclipse)
inline double visible_fraction(double alpha_s, double alpha_o, double delta) { return 1.0 - overlap_area(alpha_s, alpha_o, delta) / (M_PI * alpha_s * alpha_s); }

// From a point P (relative to the receiver's centre, any length unit) the Sun is in direction sun_dir (unit) with angular radius alpha_s; an occluding
// sphere of radius r_o has its centre at occ (same frame, same unit). Returns the visible fraction of the Sun.
inline double sun_visibility(Vec3 P, Vec3 sun_dir, double alpha_s, Vec3 occ, double r_o) {
  const Vec3 d = occ - P;
  const double dist = norm(d);
  if (dist <= r_o) return 0;                      // inside the occluder
  const Vec3 u = (1.0 / dist) * d;
  if (dot(u, sun_dir) <= 0) return 1;             // behind: cannot block the Sun
  const double alpha_o = std::asin(std::min(1.0, r_o / dist));
  const double delta = std::acos(std::clamp(dot(u, sun_dir), -1.0, 1.0));
  return visible_fraction(alpha_s, alpha_o, delta);
}

}  // namespace ohop::eclipse
