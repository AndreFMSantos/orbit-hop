#pragma once
// Retarded (light-time) position: where a body was when the light that reaches the observer at time t left it.
// Solves |x_b(t - tau) - x_obs(t)| = c tau by fixed-point iteration; the map is a contraction with factor |v_b|/c (~1e-4 for planets),
// so a handful of iterations reach 1e-12 s. Rigid-body approximation: the body is treated as a point moving as a whole.
#include <cmath>

#include "timebase.hpp"
#include "vec3.hpp"

namespace ohop::lighttime {

constexpr double kC = 299792458.0;  // m/s

struct Retarded {
  double tau = 0;    // s
  Vec3 pos;          // body position at t - tau (same frame as the callable)
  int iterations = 0;
};

// body_at(epoch) -> Vec3 position of the target; obs is the observer's position at t
template <class BodyAt>
Retarded retarded(BodyAt&& body_at, const time::Epoch& t, Vec3 obs, double tol = 1e-12) {
  Retarded r;
  r.pos = body_at(t);
  r.tau = norm(r.pos - obs) / kC;
  for (int i = 1; i <= 100; ++i) {
    r.pos = body_at(time::advance(t, -r.tau));
    const double next = norm(r.pos - obs) / kC;
    r.iterations = i;
    const bool done = std::abs(next - r.tau) < tol;
    r.tau = next;
    if (done) break;
  }
  return r;
}

}  // namespace ohop::lighttime
