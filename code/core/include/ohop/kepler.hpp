#pragma once
// Two-body (Kepler) orbits: the solver for Kepler's equation and the conversion from orbital elements to a state vector.
// Elliptic orbits only (0 <= e < 1). Units are free (use SI); angles in radians. Header-only, no dependencies beyond vec3.hpp.
#include <algorithm>
#include <cmath>

#include "vec3.hpp"

namespace ohop::kepler {

struct Elements {
  double a = 1;      // semi-major axis
  double e = 0;      // eccentricity
  double inc = 0;    // inclination to the reference plane
  double node = 0;   // longitude of the ascending node
  double argp = 0;   // argument of periapsis
  double M0 = 0;     // mean anomaly at the epoch (dt = 0)
};

struct State { Vec3 r, v; };

// Solves E - e sin E = M for the eccentric anomaly. M may be any real number; E carries the same whole number of revolutions.
// Safeguarded Newton: the root is bracketed in [m, min(m + e, pi)] for the reduced anomaly m in [0, pi], so it converges for every e < 1
// (plain Newton from E = M can diverge for e > 0.8 and small M).
inline double solve(double M, double e) {
  constexpr double kPi = 3.14159265358979323846, kTwoPi = 2 * kPi;
  const double k = std::floor((M + kPi) / kTwoPi);
  const double m0 = M - k * kTwoPi;                // [-pi, pi)
  const double sign = m0 < 0 ? -1.0 : 1.0, m = std::abs(m0);
  if (e == 0.0) return M;
  double lo = m, hi = std::min(m + e, kPi);
  double E = std::clamp(m + 0.85 * e, lo, hi);     // Danby's starting guess
  for (int it = 0; it < 100; ++it) {
    const double f = E - e * std::sin(E) - m;
    if (f > 0) hi = E; else lo = E;
    const double fp = 1.0 - e * std::cos(E);
    double next = E - f / fp;
    if (!(next > lo && next < hi)) next = 0.5 * (lo + hi);  // Newton left the bracket: bisect
    if (std::abs(next - E) <= 1e-16 * std::max(1.0, std::abs(E)) || hi - lo <= 2e-16 * std::max(1.0, E)) { E = next; break; }
    E = next;
  }
  return sign * E + k * kTwoPi;
}

inline double mean_motion(double a, double gm) { return std::sqrt(gm / (a * a * a)); }

// State for a given mean anomaly (the caller owns the time dependence, which lets bodies with secular element rates reuse it)
inline State state_from_mean_anomaly(const Elements& el, double gm, double M) {
  const double E = solve(M, el.e);
  const double cE = std::cos(E), sE = std::sin(E), b = el.a * std::sqrt(1 - el.e * el.e);
  const double x = el.a * (cE - el.e), y = b * sE;
  const double Edot = mean_motion(el.a, gm) / (1 - el.e * cE);
  const double vx = -el.a * sE * Edot, vy = b * cE * Edot;
  const double cO = std::cos(el.node), sO = std::sin(el.node), cw = std::cos(el.argp), sw = std::sin(el.argp), ci = std::cos(el.inc), si = std::sin(el.inc);
  const Vec3 P{cO * cw - sO * sw * ci, sO * cw + cO * sw * ci, sw * si};      // towards periapsis
  const Vec3 Q{-cO * sw - sO * cw * ci, -sO * sw + cO * cw * ci, cw * si};    // 90 degrees ahead in the orbital plane
  return {x * P + y * Q, vx * P + vy * Q};
}

// State dt after the epoch of the elements, with M = M0 + n dt
inline State state_from_elements(const Elements& el, double gm, double dt) {
  return state_from_mean_anomaly(el, gm, el.M0 + mean_motion(el.a, gm) * dt);
}

// Geometry of the osculating ellipse through a state: semi-axes and the in-plane unit vectors P (towards periapsis) and Q (90 degrees ahead).
// Valid for bound orbits (energy < 0). For a (near-)circular orbit P is taken along r. Used to draw orbit lines at the current instant.
struct OrbitShape {
  bool valid = false;
  double a = 0, e = 0;
  Vec3 P{1, 0, 0}, Q{0, 1, 0};
  Vec3 point(double E) const { return (a * (std::cos(E) - e)) * P + (a * std::sqrt(1 - e * e) * std::sin(E)) * Q; }
};

inline OrbitShape orbit_shape(Vec3 r, Vec3 v, double gm) {
  OrbitShape s;
  const double rn = norm(r), energy = 0.5 * dot(v, v) - gm / rn;
  if (!(energy < 0) || rn == 0) return s;
  const Vec3 h = cross(r, v);
  const Vec3 ev = (1.0 / gm) * (cross(v, h)) - (1.0 / rn) * r;  // eccentricity vector
  s.a = -gm / (2 * energy);
  s.e = norm(ev);
  s.P = s.e > 1e-12 ? (1.0 / s.e) * ev : normalize(r);
  s.Q = normalize(cross(h, s.P));
  s.valid = s.e < 1;
  return s;
}

}  // namespace ohop::kepler
