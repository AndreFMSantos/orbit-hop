// Oracles for the hop kinematics: proper time and distance against brute-force Simpson integration of beta(t) and 1/gamma(t),
// the intercept against a moving target, causality, smoothness, and the clearance test.
#include <cmath>
#include <doctest/doctest.h>

#include "ohop/trip.hpp"

using namespace ohop;
using namespace ohop::trip;

namespace {
double simpson(const std::function<double(double)>& f, double a, double b, int n) {  // n even
  const double h = (b - a) / n;
  double s = f(a) + f(b);
  for (int i = 1; i < n; ++i) s += f(a + i * h) * (i % 2 ? 4 : 2);
  return s * h / 3;
}
}  // namespace

TEST_CASE("rest-frame time and distance equal the integrals of cosh(eta) dtau and c sinh(eta) dtau (brute force Simpson, 2e6 points)") {
  for (const double beta : {0.5, 0.99, 0.9999, 0.99999}) {
    const double eta = std::atanh(beta);
    const Profile p = Profile::make(eta, 10.0, 150.0);
    const double T = p.total_tau();
    const double t = simpson([&](double s) { return p.gamma(s); }, 0, T, 2000000);
    const double d = simpson([&](double s) { return kC * std::sinh(p.eta(s)); }, 0, T, 2000000);
    CHECK(std::abs(p.total_coord_time() / t - 1) < 1e-9);
    CHECK(std::abs(p.total_distance() / d - 1) < 1e-9);
    for (const double s : {4.0, 10.0, 80.0, 160.0, 165.0, 169.0}) {
      CHECK(std::abs(p.coord_time(s) / simpson([&](double u) { return p.gamma(u); }, 0, s, 400000) - 1) < 1e-8);
      CHECK(std::abs(p.distance(s) / simpson([&](double u) { return kC * std::sinh(p.eta(u)); }, 0, s, 400000) - 1) < 1e-8);
    }
    // the same trip seen from the rest frame: dx/dt = beta c everywhere (consistency of the two integrals)
    for (const double s : {3.0, 9.0, 100.0, 163.0}) {
      const double h = 1e-4;
      const double v = (p.distance(s + h) - p.distance(s - h)) / (p.coord_time(s + h) - p.coord_time(s - h));
      CHECK(std::abs(v / (kC * p.beta(s)) - 1) < 1e-6);
    }
  }
}

TEST_CASE("the profile is smooth and fast: 0 to c in 10 s of ship time; eta, distance, time monotonic; ship time < rest-frame time") {
  const Profile p = Profile::make(std::atanh(0.9999), 10.0, 100.0);
  CHECK(p.eta(0) == 0);
  CHECK(p.eta(p.total_tau()) == 0);
  CHECK(p.eta(10.0) == doctest::Approx(p.eta_max).epsilon(1e-12));
  const double h = 1e-3;
  CHECK(std::abs(p.eta(h) / h) < 1e-6 * p.eta_max);                    // flat start (S ~ u^3)
  CHECK(std::abs(p.eta(p.total_tau() - h) / h) < 1e-6 * p.eta_max);
  double pd = -1, pt = -1;
  for (int i = 0; i <= 1000; ++i) {
    const double s = p.total_tau() * i / 1000.0;
    CHECK(p.distance(s) >= pd);
    CHECK(p.coord_time(s) >= pt);
    pd = p.distance(s); pt = p.coord_time(s);
  }
  CHECK(p.total_coord_time() > p.total_tau());
  CHECK(p.distance(p.total_tau() - 5) == doctest::Approx(p.total_distance() - p.distance(5)).epsilon(1e-12));  // mirror-symmetric ramps
  CHECK(p.coord_time(p.total_tau() - 5) == doctest::Approx(p.total_coord_time() - p.coord_time(5)).epsilon(1e-12));
}

TEST_CASE("intercept of a moving target: arrival error < 1 m, causality respected") {
  auto target = [](const time::Epoch& t) {
    const double ang = 1.7e-8 * time::diff(t, time::Epoch{0, 0.0});
    return Vec3{7.78e11 * std::cos(ang), 7.78e11 * std::sin(ang), 0};
  };
  const time::Epoch t0 = time::from_calendar(2026, 11, 23, 0, 0, 0);
  const Vec3 start{1.496e11, 0, 0}, offset{2.0e8, 1.0e8, 0};
  for (const double beta : {0.5, 0.99, 0.9999}) {
    const Plan pl = make_plan(t0, start, target, offset, beta);
    REQUIRE(pl.ok);
    const double T = pl.prof.total_coord_time();
    const Vec3 arrive = pose_at(pl, pl.prof.total_tau()).pos, want = target(time::advance(t0, T)) + offset;
    INFO("beta " << beta);
    CHECK(norm(arrive - want) < 1.0);
    CHECK(norm(pl.dir) == doctest::Approx(1.0).epsilon(1e-14));
    CHECK(T * kC > pl.distance);                       // slower than light
    CHECK(pl.prof.total_tau() < T);                    // the traveller ages less
    CHECK(pl.prof.tau_a == doctest::Approx(10.0));     // the ramps fit: 10 s from rest to cruise
  }
}

TEST_CASE("short hops shrink the ramps instead of overshooting") {
  auto target = [](const time::Epoch&) { return Vec3{3.0e9, 0, 0}; };  // 10 light-seconds
  const Plan pl = make_plan(time::Epoch{0, 0.0}, {0, 0, 0}, target, {0, 0, 0}, 0.9999);
  REQUIRE(pl.ok);
  CHECK(norm(pose_at(pl, pl.prof.total_tau()).pos - Vec3{3.0e9, 0, 0}) < 1.0);
  CHECK(pl.prof.tau_a < 10.0);
}

TEST_CASE("phases follow ship time; the pose is a pure function of it (stepping does not matter)") {
  auto target = [](const time::Epoch&) { return Vec3{4.0e11, 0, 0}; };
  const Plan pl = make_plan(time::Epoch{0, 0.0}, {0, 0, 0}, target, {0, 0, 0}, 0.99);
  const double T = pl.prof.total_tau();
  CHECK(phase_at(pl, 0.0) == Phase::Accelerate);
  CHECK(phase_at(pl, 0.5 * T) == Phase::Cruise);
  CHECK(phase_at(pl, T - 0.1) == Phase::Decelerate);
  CHECK(phase_at(pl, T) == Phase::Arrived);
  double a = 0, b = 0;
  for (int i = 0; i < 100000; ++i) a += 0.37 * T / 100000.0;
  for (int i = 0; i < 7; ++i) b += 0.37 * T / 7.0;
  CHECK(norm(pose_at(pl, a).pos - pose_at(pl, b).pos) < 1.0);  // accumulated ship time differs by ~1e-12 s, the ship moves 1e10 m per ship second
}

TEST_CASE("clearance: a segment through a sphere is detected, one that grazes past is not") {
  CHECK_FALSE(segment_clears_sphere({0, 0, 0}, {100, 0, 0}, {50, 1, 0}, 2));   // passes through
  CHECK(segment_clears_sphere({0, 0, 0}, {100, 0, 0}, {50, 3, 0}, 2));
  CHECK(segment_clears_sphere({0, 0, 0}, {100, 0, 0}, {150, 0, 0}, 2));        // beyond the end
  CHECK_FALSE(segment_clears_sphere({0, 0, 0}, {100, 0, 0}, {101, 0, 0}, 2));  // end inside the sphere
}

TEST_CASE("summarize: time on the ship and at home of a hop to a fixed target, against closed forms") {
  // a target at rest, 4.2 au away: the plan's distance is the separation, the cruise time follows from d = c (2 Ia + sinh(eta) tau_c), the ship time is
  // 2 tau_a + tau_c, the home time 2 Ia_t + cosh(eta) tau_c, and without ramps they would be d / (beta c) and d / (beta c gamma)
  const Vec3 start{0, 0, 0}, target{4.2 * 1.495978707e11, 0, 0};
  for (const double beta : {0.9, 0.99, 0.9999}) {
    const Plan pl = make_plan(time::from_calendar(2026, 11, 24, 0, 0, 0), start, [&](const time::Epoch&) { return target; }, Vec3{0, 0, 0}, beta);
    REQUIRE(pl.ok);
    const Summary s = summarize(pl);
    const double eta = std::atanh(beta), ta = pl.prof.tau_a;
    auto ramp = [&](const std::function<double(double)>& f) { return simpson([&](double u) { const double x = u / ta; return f(eta * x * x * x * (x * (6 * x - 15) + 10)); }, 0, ta, 20000); };
    const double Ix = ramp([](double e) { return std::sinh(e); }), It = ramp([](double e) { return std::cosh(e); });
    const double d = norm(target - start);
    const double tau_c = (d / kC - 2 * Ix) / std::sinh(eta);
    CHECK(s.distance == doctest::Approx(d).epsilon(1e-12));
    CHECK(s.ship_s == doctest::Approx(2 * ta + tau_c).epsilon(1e-7));
    CHECK(s.home_s == doctest::Approx(2 * It + std::cosh(eta) * tau_c).epsilon(1e-7));
    // sanity against the ramp-free numbers: within the two ramps' worth of difference, and the ship is always the shorter clock
    const double gam = std::cosh(eta);
    CHECK(std::abs(s.home_s - d / (beta * kC)) < 2 * ta * gam);
    CHECK(s.ship_s < s.home_s);
    CHECK(s.home_s > d / kC);
  }
}
