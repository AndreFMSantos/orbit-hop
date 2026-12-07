// Oracles for the Kepler solver and elements -> state: residual of Kepler's equation, conserved quantities, period from GM,
// an independent RK4 integration of the two-body problem, and velocity as the derivative of position.
#include <cmath>
#include <doctest/doctest.h>

#include "ohop/kepler.hpp"

using namespace ohop;
using namespace ohop::kepler;

namespace {
constexpr double kGM = 1.32712440041279e20;  // Sun, m^3/s^2
constexpr double kA = 1.495978707e11;        // 1 au in m
constexpr double kEcc[] = {0.0, 1e-6, 0.1, 0.5, 0.9, 0.97};
}  // namespace

TEST_CASE("Kepler's equation residual < 1e-12 for e in [0, 0.97]") {
  double worst = 0;
  for (const double e : kEcc) {
    for (int k = -1000; k <= 1000; ++k) {
      const double M = M_PI * k / 1000.0;
      const double E = solve(M, e);
      worst = std::max(worst, std::abs(E - e * std::sin(E) - M));
    }
    for (const double M : {1e-12, 1e-9, -1e-9, M_PI - 1e-9, -M_PI + 1e-9}) {
      const double E = solve(M, e);
      worst = std::max(worst, std::abs(E - e * std::sin(E) - M));
    }
  }
  CHECK(worst < 1e-12);
}

TEST_CASE("Kepler solver: multi-revolution anomalies keep the revolution offset; e = 0 is the identity") {
  const double M = 1000.5;  // many revolutions
  const double E = solve(M, 0.6);
  CHECK(std::abs(E - 0.6 * std::sin(E) - M) < 1e-10);  // |M| ~ 1e3: the rounding of M itself is ~1e-13
  CHECK(solve(2.5, 0.0) == doctest::Approx(2.5).epsilon(1e-15));
  CHECK(solve(-1.2, 0.0) == doctest::Approx(-1.2).epsilon(1e-15));
}

TEST_CASE("elements -> state: energy and angular momentum for e in [0, 0.97], arbitrary orientation") {
  double worst_e = 0, worst_h = 0;
  for (const double e : kEcc) {
    const Elements el{5.2 * kA, e, 0.4, 1.1, 2.3, 0.0};
    for (int k = 0; k < 60; ++k) {
      const State s = state_from_mean_anomaly(el, kGM, 2 * M_PI * k / 60.0 + 0.01);
      const double energy = 0.5 * dot(s.v, s.v) - kGM / norm(s.r);
      worst_e = std::max(worst_e, std::abs(energy / (-kGM / (2 * el.a)) - 1));
      const double h = norm(cross(s.r, s.v)), h_exp = std::sqrt(kGM * el.a * (1 - e * e));
      worst_h = std::max(worst_h, std::abs(h / h_exp - 1));
    }
  }
  CHECK(worst_e < 1e-12);
  CHECK(worst_h < 1e-12);
}

TEST_CASE("period from GM: the state returns after T = 2 pi sqrt(a^3 / GM)") {
  for (const double e : {0.0, 0.2, 0.9}) {
    const Elements el{9.5 * kA, e, 0.05, 0.7, 1.9, 0.3};
    const double T = 2 * M_PI * std::sqrt(el.a * el.a * el.a / kGM);
    const State s0 = state_from_elements(el, kGM, 0), s1 = state_from_elements(el, kGM, T);
    CHECK(norm(s1.r - s0.r) / el.a < 1e-9);
    CHECK(norm(s1.v - s0.v) / norm(s0.v) < 1e-9);
  }
}

TEST_CASE("perifocal rotation: i = 90 deg, node = 0, argp = 0 puts periapsis on +x and the velocity on +z") {
  const Elements el{kA, 0.3, M_PI / 2, 0, 0, 0};
  const State s = state_from_elements(el, kGM, 0);
  CHECK(s.r.x == doctest::Approx(kA * 0.7).epsilon(1e-12));
  CHECK(std::abs(s.r.y) < 1e-3);
  CHECK(std::abs(s.r.z) < 1e-3);
  CHECK(s.v.z > 0);
  CHECK(std::abs(s.v.x) < 1e-9 * s.v.z);
}

TEST_CASE("independent oracle: RK4 integration of the two-body problem matches the analytic orbit") {
  const Elements el{kA, 0.5, 0.3, 0.9, 1.7, 0.2};
  const State s0 = state_from_elements(el, kGM, 0);
  const double T = 2 * M_PI * std::sqrt(el.a * el.a * el.a / kGM);
  const int N = 40000;
  const double h = T / N;
  auto acc = [](Vec3 r) { const double d = norm(r); return (-kGM / (d * d * d)) * r; };
  Vec3 r = s0.r, v = s0.v;
  for (int i = 0; i < N; ++i) {
    const Vec3 k1r = v, k1v = acc(r);
    const Vec3 k2r = v + (0.5 * h) * k1v, k2v = acc(r + (0.5 * h) * k1r);
    const Vec3 k3r = v + (0.5 * h) * k2v, k3v = acc(r + (0.5 * h) * k2r);
    const Vec3 k4r = v + h * k3v, k4v = acc(r + h * k3r);
    r = r + (h / 6) * (k1r + 2 * k2r + 2 * k3r + k4r);
    v = v + (h / 6) * (k1v + 2 * k2v + 2 * k3v + k4v);
  }
  const State s1 = state_from_elements(el, kGM, T);
  CHECK(norm(r - s1.r) / el.a < 1e-8);
  // and a third of the way round: integrate again to T/3 with the same step size
  Vec3 r3 = s0.r, v3 = s0.v;
  for (int i = 0; i < N / 3; ++i) {
    const Vec3 k1r = v3, k1v = acc(r3);
    const Vec3 k2r = v3 + (0.5 * h) * k1v, k2v = acc(r3 + (0.5 * h) * k1r);
    const Vec3 k3r = v3 + (0.5 * h) * k2v, k3v = acc(r3 + (0.5 * h) * k2r);
    const Vec3 k4r = v3 + h * k3v, k4v = acc(r3 + h * k3r);
    r3 = r3 + (h / 6) * (k1r + 2 * k2r + 2 * k3r + k4r);
    v3 = v3 + (h / 6) * (k1v + 2 * k2v + 2 * k3v + k4v);
  }
  CHECK(norm(r3 - state_from_elements(el, kGM, (N / 3) * h).r) / el.a < 1e-8);
}

TEST_CASE("velocity is the time derivative of position (central difference)") {
  const Elements el{30 * kA, 0.3, 0.5, 2.0, 0.4, 1.0};
  for (const double t : {0.0, 1e8, 3e9, 7e9}) {
    const double dt = 100.0;
    const State s = state_from_elements(el, kGM, t);
    const Vec3 num = (1.0 / (2 * dt)) * (state_from_elements(el, kGM, t + dt).r - state_from_elements(el, kGM, t - dt).r);
    CHECK(norm(num - s.v) / norm(s.v) < 1e-7);
  }
}

TEST_CASE("orbit shape: the osculating ellipse passes through the state, with the right a and e, for any orientation") {
  for (const double e : kEcc) {
    const Elements el{3.2 * kA, e, 0.7, 2.2, 5.0, 0.0};
    for (int k = 0; k < 40; ++k) {
      const State s = state_from_mean_anomaly(el, kGM, 2 * M_PI * k / 40.0 + 0.05);
      const OrbitShape sh = orbit_shape(s.r, s.v, kGM);
      REQUIRE(sh.valid);
      CHECK(std::abs(sh.a / el.a - 1) < 1e-9);
      CHECK(std::abs(sh.e - e) < 1e-9);
      // the state is a point of the ring: find E from the position and compare
      const double cosE = (dot(s.r, sh.P) / sh.a + sh.e), sinE = dot(s.r, sh.Q) / (sh.a * std::sqrt(1 - sh.e * sh.e));
      const double E = std::atan2(sinE, cosE);
      CHECK(norm(sh.point(E) - s.r) / el.a < 1e-9);
      CHECK(std::abs(dot(sh.P, sh.Q)) < 1e-12);
      CHECK(std::abs(dot(cross(sh.P, sh.Q), s.r)) / norm(s.r) < 1e-9);  // r lies in the P-Q plane
    }
  }
  CHECK_FALSE(orbit_shape({1e11, 0, 0}, {0, 1e5, 0}, kGM).valid);  // escape speed: not a closed ellipse
}
