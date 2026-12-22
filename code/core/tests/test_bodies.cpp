// Oracles for the catalogue and the on-rails positions. Independent data: the sidereal periods published on the JPL SSD "Planetary
// Physical Parameters" page, and a few well-known geometric facts (Earth's perihelion, the lunar distance range). Exact positions are
// checked against JPL Horizons in P3; these tests catch gross data errors (a mistyped element) and frame errors.
#include <cmath>
#include <doctest/doctest.h>

#include "ohop/bodies.hpp"

using namespace ohop;

namespace {
constexpr double kAu = 1.495978707e11;
constexpr double kYear = 365.25 * 86400.0;
}  // namespace

TEST_CASE("catalogue has the expected bodies and lookup is case-insensitive") {
  CHECK(bodies::catalogue().size() == 31);
  // v3 small moons and their planets
  for (const char* m : {"phobos", "deimos"}) CHECK(bodies::catalogue()[size_t(bodies::find(m))].parent == bodies::find("mars"));
  for (const char* m : {"mimas", "enceladus", "tethys", "dione", "rhea", "iapetus"}) CHECK(bodies::catalogue()[size_t(bodies::find(m))].parent == bodies::find("saturn"));
  for (const char* m : {"miranda", "ariel", "umbriel", "titania", "oberon"}) CHECK(bodies::catalogue()[size_t(bodies::find(m))].parent == bodies::find("uranus"));
  CHECK(bodies::find("Earth") == bodies::find("earth"));
  CHECK(bodies::find("neptune") >= 0);
  CHECK(bodies::find("nonexistent") == -1);
  CHECK(bodies::catalogue()[size_t(bodies::find("moon"))].parent == bodies::find("earth"));
  CHECK(bodies::catalogue()[size_t(bodies::find("sun"))].parent == -1);
}

TEST_CASE("orbital period from a and GM matches the published sidereal period (< 1e-3)") {
  struct P { const char* name; double years; };
  const P published[] = {{"mercury", 0.2408467}, {"venus", 0.61519726}, {"earth", 1.0000174}, {"mars", 1.8808476}, {"jupiter", 11.862615},
                         {"saturn", 29.447498}, {"uranus", 84.016846}, {"neptune", 164.79132}, {"pluto", 247.92065}};
  for (const P& p : published) {
    const auto& b = bodies::catalogue()[size_t(bodies::find(p.name))];
    const double a = bodies::mean_elements(b, 0.0).a;
    const double T = 2 * M_PI * std::sqrt(a * a * a / (bodies::catalogue()[size_t(b.parent)].gm + b.gm)) / kYear;
    INFO(p.name);
    CHECK(std::abs(T / p.years - 1) < 1e-3);
  }
}

TEST_CASE("mean longitude rate agrees with the period implied by a and GM (data consistency, < 1e-3)") {
  for (const char* name : {"mercury", "venus", "earth", "mars", "jupiter", "saturn", "uranus", "neptune", "pluto"}) {
    const auto& b = bodies::catalogue()[size_t(bodies::find(name))];
    const double T_L = 360.0 / b.el.L1 * 36525.0 * 86400.0;  // seconds per revolution from the mean-longitude rate (deg per century)
    const double a = bodies::mean_elements(b, 0.0).a;
    const double T = 2 * M_PI * std::sqrt(a * a * a / (bodies::catalogue()[size_t(b.parent)].gm + b.gm));
    INFO(name);
    CHECK(std::abs(T_L / T - 1) < 1e-3);
  }
}

TEST_CASE("Earth: distance from the Sun stays within perihelion/aphelion and peaks in early July") {
  const int earth = bodies::find("earth");
  double dmin = 1e30, dmax = 0;
  int imin = 0, imax = 0;
  for (int d = 0; d < 366; ++d) {
    const Vec3 p = bodies::position(earth, time::advance(time::from_calendar(2026, 1, 1, 0, 0, 0), d * 86400.0));
    const double r = norm(p) / kAu;
    if (r < dmin) { dmin = r; imin = d; }
    if (r > dmax) { dmax = r; imax = d; }
  }
  CHECK(dmin == doctest::Approx(0.98329).epsilon(5e-4));
  CHECK(dmax == doctest::Approx(1.01671).epsilon(5e-4));
  CHECK(imin <= 6);                    // perihelion 2026-01-03
  CHECK(imax >= 180);  CHECK(imax <= 190);  // aphelion 2026-07-06 (day 186)
}

TEST_CASE("Moon: distance within the known range and a sidereal month returns it to the same direction") {
  const int earth = bodies::find("earth"), moon = bodies::find("moon");
  const auto t0 = time::from_calendar(2026, 11, 23, 0, 0, 0);
  double dmin = 1e30, dmax = 0;
  for (int k = 0; k < 2800; ++k) {
    const auto t = time::advance(t0, k * 0.01 * 86400.0 * 10);
    const double d = norm(bodies::position(moon, t) - bodies::position(earth, t));
    dmin = std::min(dmin, d); dmax = std::max(dmax, d);
  }
  CHECK(dmin > 3.56e8); CHECK(dmin < 3.70e8);
  CHECK(dmax > 4.04e8); CHECK(dmax < 4.07e8);
  const Vec3 a = normalize(bodies::position(moon, t0) - bodies::position(earth, t0));
  const Vec3 b = normalize(bodies::position(moon, time::advance(t0, 27.321661 * 86400.0)) - bodies::position(earth, time::advance(t0, 27.321661 * 86400.0)));
  CHECK(std::acos(std::min(1.0, dot(a, b))) < 0.08);  // equation-of-centre mismatch after one sidereal (not anomalistic) month is a few degrees
}

TEST_CASE("frame: orbits are expressed in ICRF, so the ecliptic pole is tilted by the obliquity from +z") {
  // The Earth's heliocentric angular momentum must be the ecliptic pole in ICRF: (0, -sin eps, cos eps), eps = 84381.448 arcsec
  const int earth = bodies::find("earth");
  const auto t = time::from_calendar(2026, 5, 1, 0, 0, 0);
  const auto s = bodies::state(earth, t);
  const Vec3 n = normalize(cross(s.r, s.v));
  const double eps = 84381.448 / 3600.0 * M_PI / 180.0;
  CHECK(std::acos(dot(n, {0, -std::sin(eps), std::cos(eps)})) < 2e-3);  // Earth's own inclination to the J2000 ecliptic is ~1e-4 rad plus EM-barycentre effects
}

TEST_CASE("Phobos and Deimos are triaxial ellipsoids whose volume is that of the mean-radius sphere; everything else is a sphere") {
  for (size_t i = 0; i < bodies::catalogue().size(); ++i) {
    const auto& b = bodies::catalogue()[i];
    const Vec3 r = bodies::triaxial_radii(int(i));
    if (b.name == "phobos" || b.name == "deimos") {
      CHECK(r.x > r.y);
      CHECK(r.y > r.z);
      CHECK(std::cbrt(r.x * r.y * r.z) == doctest::Approx(b.radius).epsilon(1e-4));
    } else {
      CHECK(r.x == 0.0);
    }
    CHECK(b.gm > 0);
    CHECK(b.radius > 0);
    if (b.parent >= 0) CHECK(b.albedo > 0);
  }
}
