// Oracles for aberration and Doppler: an independent route through the explicit Lorentz transformation of the photon 4-momentum,
// exact inverses, the Doppler/solid-angle relation, the Penrose-Terrell circle, and precision at gamma ~ 500.
#include <cmath>
#include <random>
#include <doctest/doctest.h>

#include "ohop/relativity.hpp"

using namespace ohop;
using namespace ohop::rel;

namespace {
Vec3 random_unit(std::mt19937& g) {
  std::normal_distribution<double> n;
  return normalize(Vec3{n(g), n(g), n(g)});
}

// Independent oracle: the photon from a source in direction n_s (rest frame) has 4-momentum k = (1, -n_s). Boost it into the frame moving at
// beta bhat with the Lorentz matrix; the observed source direction is minus the spatial part, the Doppler factor is k'_t / k_t.
struct Photon { Vec3 n_obs; double D; };
Photon lorentz_oracle(Vec3 n_rest, Vec3 bhat, double beta) {
  const double gam = 1.0 / std::sqrt(1.0 - beta * beta);
  const Vec3 k = -1.0 * n_rest;
  const double kb = dot(k, bhat);
  const double kt = gam * (1.0 - beta * kb);                           // k'_t = gamma (k_t - beta k.bhat), k_t = 1
  const Vec3 kp = k + ((gam - 1.0) * kb - gam * beta) * bhat;         // spatial part: k_perp + gamma (k_par - beta k_t) bhat
  return {(-1.0 / kt) * kp, kt};
}
}  // namespace

TEST_CASE("aberration and Doppler agree with the explicit Lorentz transformation of the photon 4-momentum") {
  std::mt19937 g(5);
  double worst_dir = 0, worst_D = 0;
  for (const double beta : {0.1, 0.5, 0.9, 0.99, 0.999}) {
    Motion m;
    m.eta = std::atanh(beta);
    for (int k = 0; k < 400; ++k) {
      m.bhat = random_unit(g);
      const Vec3 n = random_unit(g);
      const Photon ref = lorentz_oracle(n, m.bhat, beta);
      worst_dir = std::max(worst_dir, norm(to_observer(n, m) - ref.n_obs));
      worst_D = std::max(worst_D, std::abs(doppler_rest(n, m) / ref.D - 1));
      worst_D = std::max(worst_D, std::abs(doppler_obs(ref.n_obs, m) / ref.D - 1));
    }
  }
  CHECK(worst_dir < 1e-12);
  CHECK(worst_D < 1e-11);
}

TEST_CASE("to_observer and to_rest are exact inverses, also at gamma ~ 500 where the textbook formula fails") {
  std::mt19937 g(9);
  for (const double eta : {0.0, 0.5, 2.0, 5.3, 7.0}) {  // gamma up to 548
    Motion m;
    m.eta = eta;
    double worst = 0;
    for (int k = 0; k < 2000; ++k) {
      m.bhat = random_unit(g);
      const Vec3 n = random_unit(g);
      worst = std::max(worst, norm(to_rest(to_observer(n, m), m) - n));
    }
    CHECK(worst < 1e-12);
  }
  // a direction 1e-4 rad from the axis, seen at eta = 7: the angle is magnified, the naive cosine route would give ~0 or garbage
  Motion m;
  m.bhat = {0, 0, 1};
  m.eta = 7.0;
  const double th = 1e-4;
  const Vec3 n{std::sin(th), 0, std::cos(th)};
  const Vec3 obs = to_observer(n, m);
  const double th_obs = std::atan2(obs.x, obs.z);
  CHECK(th_obs / (th * std::exp(-7.0)) == doctest::Approx(1.0).epsilon(1e-6));  // small angles scale exactly by e^{-eta}
}

TEST_CASE("1 - beta without cancellation") {
  Motion m;
  m.eta = std::atanh(0.9999);
  CHECK(m.one_minus_beta() == doctest::Approx(1e-4).epsilon(1e-10));
  m.eta = 10.0;
  CHECK(m.one_minus_beta() == doctest::Approx(2.0 * std::exp(-20.0)).epsilon(1e-9));
  m.eta = 0;
  CHECK(m.one_minus_beta() == 1.0);
}

TEST_CASE("beta -> 0 is the identity, Doppler factor 1") {
  std::mt19937 g(2);
  Motion m;
  m.eta = 0;
  for (int k = 0; k < 100; ++k) {
    m.bhat = random_unit(g);
    const Vec3 n = random_unit(g);
    CHECK(norm(to_observer(n, m) - n) < 1e-15);
    CHECK(doppler_rest(n, m) == doctest::Approx(1.0).epsilon(1e-15));
    CHECK(doppler_obs(n, m) == doctest::Approx(1.0).epsilon(1e-15));
  }
}

TEST_CASE("solid angle transforms as 1/D^2 (numerical Jacobian of the direction map)") {
  std::mt19937 g(4);
  Motion m;
  m.eta = std::atanh(0.9);
  for (int k = 0; k < 50; ++k) {
    m.bhat = random_unit(g);
    const Vec3 n = random_unit(g);
    // two orthogonal tangent displacements of size h
    const Vec3 a = normalize(cross(n, random_unit(g))), b = cross(n, a);
    const double h = 1e-6;
    const Vec3 p0 = to_observer(n, m), pa = to_observer(normalize(n + h * a), m), pb = to_observer(normalize(n + h * b), m);
    const double area_obs = norm(cross(pa - p0, pb - p0)), area_rest = h * h;
    const double D = doppler_rest(n, m);
    CHECK(area_obs / area_rest == doctest::Approx(1.0 / (D * D)).epsilon(1e-5));
  }
}

TEST_CASE("Penrose-Terrell: a small circle of directions stays a circle (constant angle from the image of its centre)") {
  std::mt19937 g(3);
  for (const double beta : {0.5, 0.9, 0.9999}) {
    Motion m;
    m.eta = std::atanh(beta);
    m.bhat = random_unit(g);
    const Vec3 c = random_unit(g);
    const double alpha = 0.05;  // 2.9 degrees: a planet seen from a few radii
    const Vec3 a = normalize(cross(c, random_unit(g))), b = cross(c, a);
    // the image of the circle is a circle, but its centre is NOT the image of the old centre: fit the centre from three points
    Vec3 pts[3];
    for (int i = 0; i < 3; ++i) {
      const double phi = 2 * M_PI * i / 3.0;
      pts[i] = to_observer(std::cos(alpha) * c + std::sin(alpha) * (std::cos(phi) * a + std::sin(phi) * b), m);
    }
    // axis of the circle through three points on the unit sphere: normal of their plane
    const Vec3 axis = normalize(cross(pts[1] - pts[0], pts[2] - pts[0]));
    const double ref = dot(pts[0], axis);
    double worst = 0;
    for (int k = 0; k < 360; ++k) {
      const double phi = 2 * M_PI * (k + 0.37) / 360.0;
      const Vec3 q = to_observer(std::cos(alpha) * c + std::sin(alpha) * (std::cos(phi) * a + std::sin(phi) * b), m);
      worst = std::max(worst, std::abs(dot(q, axis) - ref));
    }
    INFO("beta " << beta);
    CHECK(worst < 1e-12);
  }
}

TEST_CASE("aberrated_angle: the number the hop explanation quotes, and the Lorentz oracle") {
  // at 0.9999 a source 150 deg from the heading appears at 3.0 deg (the sentence shown once per hop)
  const double a = aberrated_angle(150.0 * M_PI / 180, 0.9999) * 180 / M_PI;
  CHECK(a == doctest::Approx(3.0).epsilon(0.01));
  CHECK(std::abs(a - 3.0) < 0.05);
  // against the explicit Lorentz transformation, away from the cancellation corner
  for (const double beta : {0.3, 0.9, 0.99}) {
    for (const double deg : {10.0, 90.0, 150.0, 179.0}) {
      const double th = deg * M_PI / 180;
      const Photon ref = lorentz_oracle({std::sin(th), 0, std::cos(th)}, {0, 0, 1}, beta);
      CHECK(aberrated_angle(th, beta) == doctest::Approx(std::acos(std::clamp(ref.n_obs.z, -1.0, 1.0))).epsilon(1e-9));
    }
  }
  CHECK(aberrated_angle(0.0, 0.99) == 0.0);
  CHECK(aberrated_angle(M_PI, 0.99) == doctest::Approx(M_PI));
  CHECK(aberrated_angle(1.0, 0.0) == doctest::Approx(1.0));
}
