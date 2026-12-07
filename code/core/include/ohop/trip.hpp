#pragma once
// The hop: a straight-line trip at relativistic speed through the solar-system rest frame (ICRF axes, barycentric).
//
// Kinematics are a prescribed rapidity profile in SHIP time tau (smootherstep ramps, see Profile). This is kinematics, not a rocket equation: the
// accelerations are enormous (0 to c in 10 s of ship time is ~3e7 m/s^2, ~3e6 g); what matters is that the motion is smooth and arbitrary
// speeds are described exactly, with the rest-frame time (what the ephemeris uses) and the distance as integrals of cosh and sinh of the rapidity.
// Cruise speed is beta_max < 1: exactly c is singular (zero proper time, the whole sky collapses to a point).
//
// Intercept: the arrival point is a fixed offset from the target's centre (the point on the camera's future orbit), the target moves while we
// travel, so the cruise duration solves  x = |target(t0 + T) + offset - start|  (bisection; the target is slow, the residual is increasing).
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

#include "lighttime.hpp"
#include "timebase.hpp"
#include "vec3.hpp"

namespace ohop::trip {

constexpr double kC = lighttime::kC;

inline double smootherstep(double u) {
  u = std::clamp(u, 0.0, 1.0);
  return u * u * u * (10.0 + u * (-15.0 + 6.0 * u));
}

// Gauss-Legendre nodes and weights on [-1, 1] (Newton on P_n), computed once
struct GaussLegendre {
  std::vector<double> x, w;
  explicit GaussLegendre(int n) : x(size_t(n)), w(size_t(n)) {
    for (int i = 0; i < n; ++i) {
      double z = std::cos(M_PI * (i + 0.75) / (n + 0.5)), pp = 1;
      for (int it = 0; it < 100; ++it) {
        double p1 = 1, p2 = 0;
        for (int j = 1; j <= n; ++j) { const double p3 = p2; p2 = p1; p1 = ((2.0 * j - 1.0) * z * p2 - (j - 1.0) * p3) / j; }
        pp = n * (z * p1 - p2) / (z * z - 1.0);
        const double dz = p1 / pp;
        z -= dz;
        if (std::abs(dz) < 1e-16) break;
      }
      x[size_t(i)] = z;
      w[size_t(i)] = 2.0 / ((1.0 - z * z) * pp * pp);
    }
  }
};

// composite Gauss-Legendre of f on [a, b]
template <class F>
double integrate(F&& f, double a, double b, int panels = 16) {
  static const GaussLegendre gl(12);
  double sum = 0;
  const double h = (b - a) / panels;
  for (int p = 0; p < panels; ++p) {
    const double lo = a + p * h, mid = lo + 0.5 * h;
    for (size_t i = 0; i < gl.x.size(); ++i) sum += gl.w[i] * f(mid + 0.5 * h * gl.x[i]);
  }
  return 0.5 * h * sum;
}

// The profile is parametrised by SHIP (proper) time tau, the clock of the traveller:
//   accelerate over tau_a:  eta(tau) = eta_max S(tau / tau_a);  cruise for tau_c at eta_max;  decelerate over tau_a (mirror image).
// Then dt = cosh(eta) dtau and dx = c sinh(eta) dtau, so coordinate time t(tau) and distance x(tau) are plain integrals (Gauss-Legendre).
// Default tau_a = 10 s: "from 0 to c in ten seconds of ship time". For hops too short for the ramps to fit, tau_a shrinks.
struct Profile {
  double eta_max = 0, tau_a = 1, tau_c = 1;  // s of ship time
  double Ia_t = 0, Ia_x = 0;                 // over one ramp: int cosh(eta) dtau (s of rest-frame time), int sinh(eta) dtau (s; x = c * this)

  static Profile make(double eta_max, double tau_a, double tau_c) {
    Profile p;
    p.eta_max = eta_max; p.tau_a = tau_a; p.tau_c = tau_c;
    p.Ia_t = integrate([&](double s) { return std::cosh(p.eta_ramp(s)); }, 0, tau_a);
    p.Ia_x = integrate([&](double s) { return std::sinh(p.eta_ramp(s)); }, 0, tau_a);
    return p;
  }
  double eta_ramp(double tau) const { return eta_max * smootherstep(tau / tau_a); }
  double total_tau() const { return 2 * tau_a + tau_c; }
  double eta(double tau) const {
    if (tau <= 0 || tau >= total_tau()) return 0;
    if (tau < tau_a) return eta_ramp(tau);
    if (tau > tau_a + tau_c) return eta_ramp(total_tau() - tau);
    return eta_max;
  }
  double beta(double tau) const { return std::tanh(eta(tau)); }
  double gamma(double tau) const { return std::cosh(eta(tau)); }

  // rest-frame (coordinate) time elapsed at ship time tau
  double coord_time(double tau) const {
    tau = std::clamp(tau, 0.0, total_tau());
    auto ramp = [&](double u) { return integrate([&](double s) { return std::cosh(eta_ramp(s)); }, 0, u, 8); };
    if (tau <= tau_a) return ramp(tau);
    if (tau <= tau_a + tau_c) return Ia_t + std::cosh(eta_max) * (tau - tau_a);
    return total_coord_time() - ramp(total_tau() - tau);
  }
  double total_coord_time() const { return 2 * Ia_t + std::cosh(eta_max) * tau_c; }

  // distance travelled at ship time tau (m)
  double distance(double tau) const {
    tau = std::clamp(tau, 0.0, total_tau());
    auto ramp = [&](double u) { return integrate([&](double s) { return std::sinh(eta_ramp(s)); }, 0, u, 8); };
    if (tau <= tau_a) return kC * ramp(tau);
    if (tau <= tau_a + tau_c) return kC * (Ia_x + std::sinh(eta_max) * (tau - tau_a));
    return total_distance() - kC * ramp(total_tau() - tau);
  }
  double total_distance() const { return kC * (2 * Ia_x + std::sinh(eta_max) * tau_c); }
};

struct Plan {
  time::Epoch t0;          // departure (rest-frame time)
  Vec3 start;              // barycentric position at departure
  Vec3 dir{0, 0, 1};       // unit vector of the straight track
  Vec3 arrival_offset;     // arrival point relative to the target's centre (ICRF axes)
  Profile prof;
  double distance = 0;     // |arrival point - start|, m
  bool ok = false;
};

// What the traveller and the people at home would read off the clocks for a whole hop (m, s of rest-frame time, s of ship time)
struct Summary { double distance = 0, home_s = 0, ship_s = 0; };
inline Summary summarize(const Plan& pl) { return {pl.distance, pl.prof.total_coord_time(), pl.prof.total_tau()}; }

// target_pos(t) = barycentric position of the target at rest-frame time t
inline Plan make_plan(const time::Epoch& t0, Vec3 start, const std::function<Vec3(const time::Epoch&)>& target_pos, Vec3 arrival_offset, double beta_max,
                      double tau_ramp = 10.0) {
  Plan pl;
  pl.t0 = t0; pl.start = start; pl.arrival_offset = arrival_offset;
  const double eta_max = std::atanh(beta_max);
  auto arrival = [&](double T) { return target_pos(time::advance(t0, T)) + arrival_offset; };
  const double d0 = norm(arrival(0) - start);
  if (!(d0 > 0) || beta_max <= 0 || beta_max >= 1) return pl;
  double ta = tau_ramp;
  for (int it = 0; it < 80; ++it) {                         // the ramps must fit inside the hop: shrink them for short hops
    const Profile p = Profile::make(eta_max, ta, 0.0);
    if (p.total_distance() < 0.8 * norm(arrival(p.total_coord_time()) - start)) break;
    ta *= 0.5;
  }
  auto g = [&](double tc) {
    const Profile p = Profile::make(eta_max, ta, tc);
    return p.total_distance() - norm(arrival(p.total_coord_time()) - start);
  };
  double lo = 0, hi = std::max(1.0, 2.0 * d0 / (kC * std::sinh(eta_max)) + 1.0);
  for (int it = 0; it < 80 && g(hi) < 0; ++it) hi *= 2;
  for (int it = 0; it < 200; ++it) {
    const double mid = 0.5 * (lo + hi);
    (g(mid) < 0 ? lo : hi) = mid;
    if (hi - lo < 1e-12) break;
  }
  pl.prof = Profile::make(eta_max, ta, 0.5 * (lo + hi));
  const Vec3 a = arrival(pl.prof.total_coord_time());
  pl.distance = norm(a - start);
  pl.dir = (1.0 / pl.distance) * (a - start);
  pl.ok = true;
  return pl;
}

struct Pose {
  Vec3 pos;            // barycentric
  double eta = 0, beta = 0, gamma = 1;
  double t = 0;        // rest-frame time since departure, s
  double tau = 0;      // ship time since departure, s
};

inline Pose pose_at(const Plan& pl, double tau) {
  tau = std::clamp(tau, 0.0, pl.prof.total_tau());
  Pose p;
  p.tau = tau;
  p.t = pl.prof.coord_time(tau);
  p.pos = pl.start + pl.prof.distance(tau) * pl.dir;
  p.eta = pl.prof.eta(tau);
  p.beta = std::tanh(p.eta);
  p.gamma = std::cosh(p.eta);
  return p;
}

enum class Phase { Accelerate, Cruise, Decelerate, Arrived };
inline Phase phase_at(const Plan& pl, double tau) {
  if (tau >= pl.prof.total_tau()) return Phase::Arrived;
  if (tau < pl.prof.tau_a) return Phase::Accelerate;
  if (tau > pl.prof.tau_a + pl.prof.tau_c) return Phase::Decelerate;
  return Phase::Cruise;
}

// Does the segment start -> end stay clear of a sphere (centre c, radius r)? Distance from the centre to the segment must exceed r.
inline bool segment_clears_sphere(Vec3 a, Vec3 b, Vec3 c, double r) {
  const Vec3 ab = b - a;
  const double len2 = dot(ab, ab);
  const double u = len2 > 0 ? std::clamp(dot(c - a, ab) / len2, 0.0, 1.0) : 0.0;
  return norm(a + u * ab - c) > r;
}

}  // namespace ohop::trip
