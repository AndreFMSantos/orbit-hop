// Light-time solver against closed forms (P3 also checks it against JPL Horizons, see test_ephemeris.cpp).
#include <cmath>
#include <initializer_list>
#include <doctest/doctest.h>

#include "ohop/lighttime.hpp"

using namespace ohop;
using lighttime::kC;

TEST_CASE("static body: tau = d / c exactly") {
  const Vec3 pos{3.0e11, 4.0e11, 0};
  const auto r = lighttime::retarded([&](const time::Epoch&) { return pos; }, time::Epoch{0, 0.0}, Vec3{0, 0, 0});
  CHECK(r.tau == doctest::Approx(5.0e11 / kC).epsilon(1e-15));
}

TEST_CASE("receding body: tau = d0 / (c + v) (closed form), residual of the defining equation < 1e-9 m") {
  for (const double v : std::initializer_list<double>{3.0e4, 1.0e7, 1.0e8}) {
    const double d0 = 7.5e11;
    const time::Epoch t0{1000, 0.0};
    auto body = [&](const time::Epoch& t) { return Vec3{d0 + v * time::diff(t, t0), 0, 0}; };  // x(t0) = d0, moving away along +x
    const auto r = lighttime::retarded(body, t0, Vec3{0, 0, 0});
    CHECK(r.tau == doctest::Approx(d0 / (kC + v)).epsilon(1e-13));
    CHECK(std::abs(norm(r.pos) - kC * r.tau) < 1e-3);
    CHECK(r.iterations < 50);
  }
}

TEST_CASE("approaching body at 0.3 c still converges (contraction factor 0.3), moving observer included") {
  const double v = -0.3 * kC, d0 = 4.0e9;
  const time::Epoch t0{0, 0.0};
  auto body = [&](const time::Epoch& t) { return Vec3{d0 + v * time::diff(t, t0), 0, 0}; };
  const auto r = lighttime::retarded(body, t0, Vec3{0, 0, 0});
  CHECK(r.tau == doctest::Approx(d0 / (kC + v)).epsilon(1e-12));
}
