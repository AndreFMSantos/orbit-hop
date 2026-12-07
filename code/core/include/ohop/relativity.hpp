#pragma once
// Special relativity for an observer moving at velocity v = beta c through the (solar-system) rest frame: aberration of directions and the
// Doppler factor. Mirrored by shaders/relativity.glsl; the selftest compares both.
//
// Conventions. Directions are unit vectors FROM the observer TOWARDS the source (where the light comes from). `bhat` is the unit vector of the
// observer's velocity, eta = atanh(beta) its rapidity. theta is the angle between a direction and bhat.
//   rest frame  -> observer frame:   tan(theta' / 2) = e^{-eta} tan(theta / 2)      (objects crowd towards the direction of motion)
//   observer    -> rest frame:       tan(theta  / 2) = e^{+eta} tan(theta' / 2)
//   Doppler factor (observed / emitted frequency) D = 1 / (gamma (1 - beta cos theta')) = gamma (1 + beta cos theta)
// Working with tan(theta/2) and with 1 - beta computed from the rapidity keeps full precision at gamma ~ 1e3 where cos(theta) and 1 - beta cancel
// (the textbook cos(theta') = (cos(theta) + beta) / (1 + beta cos(theta)) loses the angle near the direction of motion).
#include <algorithm>
#include <cmath>

#include "vec3.hpp"

namespace ohop::rel {

struct Motion {
  Vec3 bhat{0, 0, 1};
  double eta = 0;  // rapidity
  double beta() const { return std::tanh(eta); }
  double gamma() const { return std::cosh(eta); }
  // 1 - beta without cancellation: 1 - tanh(eta) = 2 e^{-eta} / (e^{eta} + e^{-eta}) = 2 / (e^{2 eta} + 1)
  double one_minus_beta() const { return 2.0 / (std::exp(2.0 * eta) + 1.0); }
};

// split a direction into the angle theta from bhat and the unit vector of its perpendicular part (zero vector on the axis)
struct Polar { double theta; Vec3 perp; };
inline Polar polar(Vec3 n, Vec3 bhat) {
  const double c = dot(n, bhat);
  const Vec3 p = n - c * bhat;
  const double s = norm(p);
  return {std::atan2(s, c), s > 0 ? (1.0 / s) * p : Vec3{0, 0, 0}};
}
inline Vec3 from_polar(double theta, Vec3 perp, Vec3 bhat) { return std::cos(theta) * bhat + std::sin(theta) * perp; }

inline Vec3 to_observer(Vec3 n_rest, const Motion& m) {
  const Polar p = polar(n_rest, m.bhat);
  const double th = 2.0 * std::atan(std::exp(-m.eta) * std::tan(0.5 * p.theta));
  return from_polar(th, p.perp, m.bhat);
}

inline Vec3 to_rest(Vec3 n_obs, const Motion& m) {
  const Polar p = polar(n_obs, m.bhat);
  const double th = 2.0 * std::atan(std::exp(m.eta) * std::tan(0.5 * p.theta));
  return from_polar(th, p.perp, m.bhat);
}

// The angle from the heading at which a source that is `theta` from it in the rest frame appears to a traveller at speed beta c (the sky crowds ahead):
// tan(theta' / 2) = sqrt((1 - beta) / (1 + beta)) tan(theta / 2). At 0.9999 a source 150 deg behind the heading appears at 3.0 deg.
inline double aberrated_angle(double theta, double beta) {
  const double eta = std::atanh(std::clamp(beta, 0.0, 1.0 - 1e-15));
  return 2.0 * std::atan(std::exp(-eta) * std::tan(0.5 * theta));
}

// Doppler factor for a source seen in the direction n_obs (observer frame): 1 / (gamma (1 - beta cos theta')) with
// 1 - beta cos = (1 - beta) + 2 beta sin^2(theta'/2)
inline double doppler_obs(Vec3 n_obs, const Motion& m) {
  const Polar p = polar(n_obs, m.bhat);
  const double s = std::sin(0.5 * p.theta);
  return 1.0 / (m.gamma() * (m.one_minus_beta() + 2.0 * m.beta() * s * s));
}

// same for a direction given in the rest frame: D = gamma (1 + beta cos theta)
inline double doppler_rest(Vec3 n_rest, const Motion& m) { return m.gamma() * (1.0 + m.beta() * dot(n_rest, m.bhat)); }

}  // namespace ohop::rel
