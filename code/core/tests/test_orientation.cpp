// IAU rotational elements against JPL Horizons: the sub-observer longitude and latitude of each body, seen from Earth's centre
// (from the Moon's centre for Earth), light-time corrected: body position and orientation at t - tau, observer at t.
// Horizons reports planetographic longitude (positive west for the planets, positive east for the Earth, Moon and Sun) and planetographic
// latitude; we compute planetocentric and convert with tan(phi_g) = tan(phi_c) / (b/a)^2.
#include <cmath>
#include <fstream>
#include <sstream>
#include <doctest/doctest.h>

#include "ohop/bodies.hpp"
#include "ohop/json.hpp"
#include "ohop/lighttime.hpp"
#include "ohop/orientation.hpp"

using namespace ohop;

namespace {
double wrap180(double d) { return std::remainder(d, 360.0); }
// polar / equatorial radius (IAU), to convert our planetocentric latitude to the planetographic one Horizons reports
double polar_ratio(const std::string& n) {
  if (n == "jupiter") return 66854.0 / 71492.0;
  if (n == "saturn") return 54364.0 / 60268.0;
  if (n == "uranus") return 24973.0 / 25559.0;
  if (n == "neptune") return 24341.0 / 24764.0;
  if (n == "mars") return 3376.2 / 3396.19;
  if (n == "earth") return 6356.7519 / 6378.1366;
  return 1.0;
}
// v3 small moons: Horizons reports the planetographic latitude on an oblate spheroid with the moon's LONGEST axis a as equatorial radius and its
// polar axis c (pck00011 BODYnnn_RADII): measured 2026-12-19, it fits Mimas to 0.14 deg where the full triaxial ellipsoid misses by 2 deg.
// Phobos and Deimos are excluded from the latitude check: there the implied (c/a)^2 changes from sample to sample (Deimos 0.27 to 0.41), so
// Horizons follows a shape model no ellipsoid reproduces. Their pole is checked through the longitude (it moves with the pole) and the latitude's sign.
Vec3 moon_radii(const std::string& n) {
  if (n == "phobos") return {13.0, 11.4, 9.1};
  if (n == "deimos") return {7.8, 6.0, 5.1};
  if (n == "mimas") return {207.8, 196.7, 190.6};
  if (n == "enceladus") return {256.6, 251.4, 248.3};
  if (n == "tethys") return {538.4, 528.3, 526.3};
  if (n == "dione") return {563.4, 561.3, 559.6};
  if (n == "rhea") return {765.0, 763.1, 762.4};
  if (n == "iapetus") return {745.7, 745.7, 712.1};
  if (n == "miranda") return {240.4, 234.2, 232.9};
  if (n == "ariel") return {581.1, 577.9, 577.7};
  return {1, 1, 1};
}
// planetographic latitude (deg) of the sub-observer point given its planetocentric longitude (east) and latitude (rad)
double graphic_lat(const std::string& n, double lon_east, double lat_c) {
  const Vec3 r = moon_radii(n);
  if (r.x == 1.0 && r.y == 1.0 && r.z == 1.0) {
    const double ratio = polar_ratio(n);
    return std::atan(std::tan(lat_c) / (ratio * ratio)) / orient::kDeg;
  }
  (void)lon_east;
  const double ratio = r.z / r.x;
  return std::atan(std::tan(lat_c) / (ratio * ratio)) / orient::kDeg;
}

json::Value read_fixture(const char* file) {
  std::ifstream f(std::string(OHOP_FIXTURE_DIR "/") + file);
  REQUIRE_MESSAGE(bool(f), file);
  std::stringstream ss;
  ss << f.rdbuf();
  json::Value fx;
  std::string err;
  REQUIRE_MESSAGE(json::parse(ss.str(), fx, err), err);
  return fx;
}

void check_sub_observer(const json::Value* so, double tol_deg);
}  // namespace

TEST_CASE("pole, prime meridian and the sub-observer point match Horizons (longitude and latitude < 0.25 deg)") {
  static eph::Ephemeris e;
  std::string err;
  REQUIRE_MESSAGE(e.load(OHOP_EPH_FILE, &err), err);
  bodies::set_ephemeris(&e);
  const json::Value fx = read_fixture("horizons_states.json");
  const json::Value* so = fx.get("sub_observer");
  REQUIRE_MESSAGE(so, "run: uv run tools/bake_ephemeris.py fixtures_orient");
  check_sub_observer(so, 0.25);
  bodies::set_ephemeris(nullptr);
}

// v3 small moons: every pck00011 term, against Horizons' sub-Earth points (tools/bake_ephemeris.py fixtures_moons), positions from moons.obe
TEST_CASE("small moons: pole, prime meridian and sub-observer point match Horizons (< 0.25 deg)") {
  static eph::Ephemeris e, m;
  std::string err;
  REQUIRE_MESSAGE(e.load(OHOP_EPH_FILE, &err), err);
  REQUIRE_MESSAGE(m.load(OHOP_MOONS_FILE, &err), err);
  bodies::set_ephemeris(&e);
  bodies::set_moon_ephemeris(&m);
  const json::Value fx = read_fixture("horizons_moons.json");
  const json::Value* so = fx.get("sub_observer");
  REQUIRE(so);
  CHECK(so->keys.size() == 13);
  check_sub_observer(so, 0.25);
  bodies::set_ephemeris(nullptr);
  bodies::set_moon_ephemeris(nullptr);
}

namespace {
void check_sub_observer(const json::Value* so, double tol_deg) {
  for (size_t k = 0; k < so->keys.size(); ++k) {
    const std::string& name = so->keys[k];
    const int body = bodies::find(name), obs = bodies::find(so->vals[k].str("observer", "earth")), oi = orient::find(name);
    REQUIRE(body >= 0);
    REQUIRE(oi >= 0);
    double worst_east = 0, worst_west = 0, worst_lat = -1e9;
    for (const json::Value& s : so->vals[k].get("samples")->a) {
      const double ts = s.num("t", 0), w = std::floor(ts);
      const time::Epoch t{int64_t(w), ts - w};
      const Vec3 o = bodies::position(obs, t);
      const auto r = lighttime::retarded([&](const time::Epoch& x) { return bodies::position(body, x); }, t, o);
      const time::Epoch tb = time::advance(t, -r.tau);
      const orient::SubPoint sp = orient::sub_point(orient::body_to_icrf(oi, tb), o - r.pos);
      const double lon_e = sp.lon_east / orient::kDeg, lat = sp.lat / orient::kDeg;
      worst_east = std::max(worst_east, std::abs(wrap180(lon_e - s.num("lon", 0))));
      worst_west = std::max(worst_west, std::abs(wrap180(-lon_e - s.num("lon", 0))));
      const double lat_g = graphic_lat(name, sp.lon_east, sp.lat);  // planetographic (== planetocentric for spheres)
      (void)lat;
      if (name == "phobos" || name == "deimos") worst_lat = std::max(worst_lat, (lat_g * s.num("lat", 0) > 0 || std::abs(s.num("lat", 0)) < 1.0) ? -1.0 : 1.0);
      else worst_lat = std::max(worst_lat, std::abs(lat_g - s.num("lat", 0)) - tol_deg);
    }
    const bool east = worst_east < worst_west;
    const double lon_err = std::min(worst_east, worst_west);
    MESSAGE(name << ": longitude convention " << (east ? "east" : "west") << ", worst error " << lon_err << " deg, latitude margin " << worst_lat << " deg");
    CHECK(lon_err < tol_deg);
    CHECK(worst_lat < 0.0);
    // IAU planetographic longitude: east-positive for the Sun, Earth and Moon and for retrograde rotators (Venus, Uranus, Triton: W decreasing), west-positive
    // otherwise; Pluto and Charon are the exception (W increasing, yet east-positive: the New Horizons convention, IAU 2015) and Horizons follows it
    const bool expect_east = name == "sun" || name == "earth" || name == "moon" || name == "pluto" || name == "charon" || orient::kElements[size_t(oi)].w1 < 0;
    CHECK(east == expect_east);
  }
}
}  // namespace

// The Moon's pole moves visibly at 1 month/s. It is the IAU series, not a bug: the spin axis precesses about the ecliptic pole every 18.6 years (term E1, the
// regression of the lunar node) at 1.54 deg from it. Sampled the way the window samples it (60 fps at 1 month/s = 0.507 d per frame) it must be smooth:
// no jump, no aliasing of the short terms (the shortest has a 13.6 d period, 27 frames), and the excursion is the precession cone and nothing else.
TEST_CASE("the Moon's pole at 1 month/s: smooth IAU precession about the ecliptic pole, no aliasing") {
  const int oi = orient::find("moon");
  REQUIRE(oi >= 0);
  const Vec3 ecl = bodies::ecliptic_to_icrf(Vec3{0, 0, 1});
  auto pole = [&](double days) { return orient::body_to_icrf(oi, time::advance(time::from_calendar(2026, 11, 25, 0, 0, 0), days * 86400.0)).apply(Vec3{0, 0, 1}); };
  auto deg = [](Vec3 a, Vec3 b) { return std::atan2(norm(cross(a, b)), dot(a, b)) * 180.0 / 3.14159265358979323846; };
  const double step = 2629800.0 / 60.0 / 86400.0;  // days per frame
  const int frames = int(20 * 365.25 / step);      // more than one 18.6 yr cycle
  Vec3 prev = pole(0);
  double prev_move = 0, max_move = 0, max_jerk = 0, lo = 1e9, hi = -1e9;
  for (int i = 1; i <= frames; ++i) {
    const Vec3 p = pole(i * step);
    const double move = deg(prev, p), cone = deg(p, ecl);
    max_move = std::max(max_move, move);
    if (i > 1) max_jerk = std::max(max_jerk, std::abs(move - prev_move));
    lo = std::min(lo, cone); hi = std::max(hi, cone);
    prev = p; prev_move = move;
  }
  MESSAGE("per frame at 1 month/s: pole moves at most " << max_move << " deg, frame-to-frame change at most " << max_jerk << " deg; cone about the ecliptic pole " << lo << " to " << hi << " deg");
  CHECK(max_move < 0.0046);  // 1.54 deg x 2 pi / (18.6 yr / 0.507 d) = 0.0044 deg: the precession alone
  CHECK(max_jerk < 3e-4);    // smooth: no discontinuity, no aliasing
  CHECK(lo > 1.45);
  CHECK(hi < 1.65);
}
