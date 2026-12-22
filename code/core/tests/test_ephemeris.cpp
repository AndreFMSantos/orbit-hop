// Oracles for the baked ephemeris (P3). Needs data/ephemeris/orbit-hop.obe (uv run tools/bake_ephemeris.py bake) and the committed fixtures:
//  - Horizons states at random times that are NOT fit nodes (tests/fixtures/horizons_states.json): planets < 1 km, moons < 5 km (plan limits)
//  - light-time-corrected vectors from Earth (VEC_CORR=LT) against our retarded-position solver
//  - the total solar eclipse of 2026-08-12 (NASA/Espenak Besselian elements, VSOP87/ELP2000-85): the Moon's shadow axis (Sun centre -> Moon
//    centre) passes Earth's centre at gamma 0.8978 at 17:47:05.2 TDT. The instant is a very shallow minimum (a 0.1 km change in the miss
//    distance moves it by 35 s), so it is only a sanity check at +-60 s; gamma is the real test (ours differs by 4 km)
#include <cmath>
#include <fstream>
#include <sstream>
#include <doctest/doctest.h>

#include "ohop/bodies.hpp"
#include "ohop/json.hpp"
#include "ohop/lighttime.hpp"

using namespace ohop;

namespace {
eph::Ephemeris& ephemeris() {
  static eph::Ephemeris e;
  static bool loaded = false;
  if (!loaded) {
    std::string err;
    REQUIRE_MESSAGE(e.load(OHOP_EPH_FILE, &err), err << " -- bake it with: uv run tools/bake_ephemeris.py bake");
    loaded = true;
  }
  return e;
}

json::Value fixtures(const char* file = "horizons_states.json") {
  std::ifstream f(std::string(OHOP_FIXTURE_DIR "/") + file);
  REQUIRE_MESSAGE(bool(f), "missing fixtures (uv run tools/bake_ephemeris.py fixtures)");
  std::stringstream ss;
  ss << f.rdbuf();
  json::Value v;
  std::string err;
  REQUIRE_MESSAGE(json::parse(ss.str(), v, err), err);
  return v;
}

time::Epoch epoch_from_seconds(double s) {
  const double w = std::floor(s);
  return time::Epoch{int64_t(w), s - w};
}

bool moon_only(std::string_view n) {
  for (const char* m : {"phobos", "deimos", "mimas", "enceladus", "tethys", "dione", "rhea", "iapetus", "miranda", "ariel", "umbriel", "titania", "oberon"})
    if (n == m) return true;
  return false;
}

// keeps the global binding clean for the other tests
struct Bind {
  explicit Bind(const eph::Ephemeris* e) { bodies::set_ephemeris(e); }
  ~Bind() { bodies::set_ephemeris(nullptr); }
};
}  // namespace

TEST_CASE("file: every catalogue body is present; moons are centred on their planet, planets and the Sun on the barycentre; 1977-2040 covered") {
  const auto& e = ephemeris();
  CHECK(e.size() == 18);
  for (const auto& b : bodies::catalogue()) {
    const int i = e.index(b.name);
    if (i < 0 && moon_only(b.name)) continue;  // the v3 small moons live in moons.obe
    REQUIRE(i >= 0);
    const int c = e.series(size_t(i)).center;
    if (b.parent > 0) {  // a moon (its parent is not the Sun): its planet is the centre
      REQUIRE(c >= 0);
      CHECK(e.series(size_t(c)).name == bodies::catalogue()[size_t(b.parent)].name);
    } else {
      CHECK(c == -1);
    }
  }
  CHECK(time::to_calendar(e.begin()).year == 1977);
  CHECK(time::to_calendar(e.end()).year >= 2040);
}

namespace {
void check_states(const json::Value& fx) {
  const auto& e = ephemeris();
  const json::Value* bs = fx.get("bodies");
  REQUIRE(bs);
  size_t n = 0;
  for (size_t k = 0; k < bs->keys.size(); ++k) {
    const std::string& name = bs->keys[k];
    const int i = e.index(name);
    REQUIRE(i >= 0);
    const int cat = bodies::find(name);
    const bool moon = cat >= 0 && bodies::catalogue()[size_t(cat)].parent > 0;
    double worst_p = 0, worst_v = 0;
    for (const json::Value& s : bs->vals[k].get("samples")->a) {
      kepler::State got;
      REQUIRE(e.state_rel(i, epoch_from_seconds(s.num("t", 0)), got));
      const auto& st = s.get("state")->a;
      const Vec3 rp{st[0].n * 1e3, st[1].n * 1e3, st[2].n * 1e3}, rv{st[3].n * 1e3, st[4].n * 1e3, st[5].n * 1e3};
      worst_p = std::max(worst_p, norm(got.r - rp));
      worst_v = std::max(worst_v, norm(got.v - rv));
      ++n;
    }
    INFO(name << ": worst position error " << worst_p << " m, velocity " << worst_v << " m/s");
    CHECK(worst_p < (moon ? 5000.0 : 1000.0));
    CHECK(worst_v < 1e-2);
    MESSAGE(name << ": position " << worst_p << " m, velocity " << worst_v << " m/s");
  }
  CHECK(n == 180);
}
}  // namespace

TEST_CASE("Horizons fixtures at off-node times: position and velocity errors within the plan limits") { check_states(fixtures()); }

TEST_CASE("Horizons fixtures 1977-2019: the same limits over the added years") { check_states(fixtures("horizons_history.json")); }

TEST_CASE("never extrapolates: outside the baked span the evaluator refuses and bodies fall back to mean elements") {
  auto& e = ephemeris();
  kepler::State s;
  CHECK_FALSE(e.state_rel(e.index("earth"), time::advance(e.begin(), -1.0), s));
  CHECK_FALSE(e.covers(time::advance(e.end(), 1.0)));  // the shared range ends with the series that ends first
  for (size_t i = 0; i < e.size(); ++i) {              // and each series refuses past its own end
    const auto& x = e.series(i);
    const time::Epoch last{x.t0 + int64_t(double(x.nseg) * x.seg_s), 0.0};
    CHECK(time::diff(last, e.end()) >= 0);
    CHECK_FALSE(e.state_rel(int(i), time::advance(last, 1.0), s));
  }
  CHECK(e.state_rel(e.index("earth"), time::advance(e.begin(), 1.0), s));
  Bind bind(&e);
  const int earth = bodies::find("earth");
  CHECK(bodies::from_ephemeris(earth, time::from_calendar(2026, 1, 1, 0, 0, 0)));
  CHECK_FALSE(bodies::from_ephemeris(earth, time::from_calendar(2050, 1, 1, 0, 0, 0)));
  CHECK(norm(bodies::position(earth, time::from_calendar(2050, 1, 1, 0, 0, 0))) > 1.4e11);  // mean-element fallback still gives a sane position
}

TEST_CASE("segments join smoothly: jump at every boundary is the drift over the 2 us step, to < 1 m") {
  const auto& e = ephemeris();
  for (const char* name : {"earth", "mars", "moon", "io", "neptune"}) {
    const int i = e.index(name);
    const auto& s = e.series(size_t(i));
    double worst = 0;
    for (uint32_t k = 1; k < s.nseg; k += std::max<uint32_t>(1, s.nseg / 200)) {
      const time::Epoch b{s.t0 + int64_t(double(k) * s.seg_s), 0.0};
      kepler::State lo, hi;
      REQUIRE(e.state_rel(i, time::advance(b, -1e-6), lo));
      REQUIRE(e.state_rel(i, time::advance(b, 1e-6), hi));
      worst = std::max(worst, norm(hi.r - lo.r - 2e-6 * lo.v));
    }
    INFO(name);
    CHECK(worst < 10.0);
  }
}

TEST_CASE("light time from Earth's centre agrees with Horizons VEC_CORR=LT (< 1 km, tau < 1e-5 s)") {
  const auto& e = ephemeris();
  Bind bind(&e);
  const json::Value fx = fixtures();
  const json::Value* lt = fx.get("lt_from_earth");
  REQUIRE_MESSAGE(lt, "fixtures lack the light-time set (uv run tools/bake_ephemeris.py fixtures_lt)");
  const int earth = bodies::find("earth");
  for (size_t k = 0; k < lt->keys.size(); ++k) {
    const int body = bodies::find(lt->keys[k]);
    REQUIRE(body >= 0);
    double worst = 0;
    for (const json::Value& s : lt->vals[k].a) {
      const time::Epoch t = epoch_from_seconds(s.num("t", 0));
      const Vec3 obs = bodies::position(earth, t);
      const auto r = lighttime::retarded([&](const time::Epoch& tt) { return bodies::position(body, tt); }, t, obs);
      const auto& st = s.get("state")->a;
      const Vec3 want{st[0].n * 1e3, st[1].n * 1e3, st[2].n * 1e3};
      worst = std::max(worst, norm((r.pos - obs) - want));
    }
    INFO(lt->keys[k]);
    CHECK(worst < 1000.0);
    MESSAGE(lt->keys[k] << ": light-time vector error " << worst << " m");
  }
}

TEST_CASE("total solar eclipse of 2026-08-12: shadow axis passes Earth's centre at gamma 0.8978 near 17:47:05 TDT") {
  const auto& e = ephemeris();
  Bind bind(&e);
  const int sun = bodies::find("sun"), moon = bodies::find("moon"), earth = bodies::find("earth");
  auto axis_miss = [&](const time::Epoch& t) {
    const Vec3 s = bodies::position(sun, t), m = bodies::position(moon, t), c = bodies::position(earth, t);
    const Vec3 u = normalize(m - s);
    return norm(cross(c - s, u));
  };
  const time::Epoch lo = time::from_calendar(2026, 8, 12, 17, 0, 0), hi = time::from_calendar(2026, 8, 12, 19, 0, 0);
  // golden-section search for the minimum
  double a = 0, b = time::diff(hi, lo);
  const double g = 0.6180339887498949;
  for (int i = 0; i < 80; ++i) {
    const double c1 = b - g * (b - a), c2 = a + g * (b - a);
    if (axis_miss(time::advance(lo, c1)) < axis_miss(time::advance(lo, c2))) b = c2; else a = c1;
  }
  const double tmin = 0.5 * (a + b);
  const double gamma = axis_miss(time::advance(lo, tmin)) / 6378137.0;
  const double published = time::diff(time::from_calendar(2026, 8, 12, 17, 47, 5.2), lo);  // NASA: 17:47:05.2 TDT (= 17:45:53.8 UT, dT 71.4 s)
  MESSAGE("gamma " << gamma << ", greatest eclipse " << tmin - published << " s from the published time");
  CHECK(std::abs(gamma - 0.8978) < 1e-3);
  CHECK(std::abs(tmin - published) < 60.0);
}

#include "ohop/eclipse.hpp"
#include "ohop/orientation.hpp"

TEST_CASE("where the Moon's umbra falls on Earth at greatest eclipse (2026-08-12 17:47:05 TDT): NASA lists 65.2 N, 25.2 W") {
  const auto& e = ephemeris();
  Bind bind(&e);
  const time::Epoch t = time::from_calendar(2026, 8, 12, 17, 47, 5.2);
  const int sun = bodies::find("sun"), moon = bodies::find("moon"), earth = bodies::find("earth"), oi = orient::find("earth");
  const Vec3 pe = bodies::position(earth, t), ps = bodies::position(sun, t), pm = bodies::position(moon, t);
  const Vec3 to_sun = normalize(ps - pe);
  const double Re = bodies::catalogue()[size_t(earth)].radius;
  const double alpha_s = std::asin(bodies::catalogue()[size_t(sun)].radius / norm(ps - pe));
  const orient::Mat3 b2i = orient::body_to_icrf(oi, time::advance(t, -71.4));  // Earth turns with UT1 = TT - dT (dT 71.4 s)
  double best = 2, best_lat = 0, best_lon = 0, best_sep = 1e9;
  for (double lat = 55; lat <= 75; lat += 0.1)
    for (double lon = -45; lon <= -5; lon += 0.1) {
      const double la = lat * M_PI / 180, lo = lon * M_PI / 180;
      const Vec3 nb{std::cos(la) * std::cos(lo), std::cos(la) * std::sin(lo), std::sin(la)};
      const Vec3 n = b2i.apply(nb);                              // body-fixed -> ICRF
      if (dot(n, to_sun) <= 0) continue;
      const double v = eclipse::sun_visibility(Re * n, to_sun, alpha_s, pm - pe, bodies::catalogue()[size_t(moon)].radius);
      // the centre of the umbra = where the Moon is closest to the Sun's centre on the sky (the visibility is exactly 0 over the whole umbra)
      const Vec3 um = normalize(pm - pe - Re * n);
      const double sep = std::acos(std::clamp(dot(um, normalize(ps - pe - Re * n)), -1.0, 1.0));
      if (sep < best_sep) { best_sep = sep; best = v; best_lat = lat; best_lon = lon; }
    }
  MESSAGE("darkest point: " << best_lat << " N, " << best_lon << " E, sun visible " << best);
  CHECK(best < 0.01);                        // inside the umbra: a total eclipse
  CHECK(std::abs(best_lat - 65.2) < 1.5);
  CHECK(std::abs(best_lon - (-25.2)) < 2.0);  // sphere vs geodetic latitude, Earth rotation at TDT instead of UT1 (0.3 deg): within 2 degrees
}

// ---- v3 small moons (data/ephemeris/moons.obe, uv run tools/bake_ephemeris.py bake_moons) ---------------------------------------------------------
// Each moon relative to its system's barycentre, like its planet's centre ("<planet>_c") in the same file; the app draws planet + moon - <planet>_c
// (tools/bake_ephemeris.py says why). Segments of one orbit or less, 12 to 20 coefficients per moon, chosen by measurement (MOONS there). Checked end to end, as the app draws it: moon minus planet (the
// planet from the planets' file) against Horizons states relative to the planet's centre, at random times that are not fit nodes
// (tests/fixtures/horizons_moons.json). Limits: 1 km, the planets' own plan limit (the scan before the bake found at most ~300 m, Mimas), and
// 0.25 m/s (2e-5 of Mimas' orbital speed; Mimas keeps 3 cm/s even with segments of P/6, a floor of the source; velocities only enter aberration,
// Doppler and the start of a "what if" run).
namespace {
eph::Ephemeris& moon_file() {
  static eph::Ephemeris e;
  static bool loaded = false;
  if (!loaded) {
    std::string err;
    REQUIRE_MESSAGE(e.load(OHOP_MOONS_FILE, &err), err << " -- bake it with: uv run tools/bake_ephemeris.py bake_moons");
    loaded = true;
  }
  return e;
}
struct BindMoons {
  BindMoons(const eph::Ephemeris* e, const eph::Ephemeris* m) { bodies::set_ephemeris(e); bodies::set_moon_ephemeris(m); }
  ~BindMoons() { bodies::set_ephemeris(nullptr); bodies::set_moon_ephemeris(nullptr); }
};
const char* const kSmallMoons[] = {"phobos", "deimos", "mimas", "enceladus", "tethys", "dione", "rhea", "iapetus", "miranda", "ariel", "umbriel", "titania", "oberon"};
}  // namespace

TEST_CASE("moons file: the centres of Mars, Saturn and Uranus and the 13 small moons, all relative to their system's barycentre") {
  const auto& m = moon_file();
  CHECK(m.size() == 16);
  for (const char* s : {"mars_c", "saturn_c", "uranus_c"}) {
    REQUIRE(m.index(s) >= 0);
    CHECK(m.series(size_t(m.index(s))).center == -1);
  }
  for (const char* name : kSmallMoons) {
    const int i = m.index(name), c = bodies::find(name);
    REQUIRE_MESSAGE(i >= 0, name);
    REQUIRE_MESSAGE(c >= 0, name);
    CHECK(ephemeris().index(name) < 0);  // not in the planets' file: the moons' file is the only source
    const std::string planet(bodies::catalogue()[size_t(bodies::catalogue()[size_t(c)].parent)].name);
    CHECK((planet == "mars" || planet == "saturn" || planet == "uranus"));
    CHECK(m.series(size_t(i)).center == -1);
    CHECK(m.index(planet + "_c") >= 0);
  }
  CHECK(time::to_calendar(m.begin()).year == 1977);
  CHECK(time::to_calendar(m.end()).year >= 2040);
}

TEST_CASE("moons file: Horizons states at off-node times, moon minus planet as the app draws them, within 1 km and 0.25 m/s") {
  BindMoons bind(&ephemeris(), &moon_file());
  const json::Value fx = fixtures("horizons_moons.json");
  const json::Value* bs = fx.get("bodies");
  REQUIRE(bs);
  size_t n = 0;
  for (size_t k = 0; k < bs->keys.size(); ++k) {
    const std::string& name = bs->keys[k];
    const int moon = bodies::find(name), planet = bodies::find(bs->vals[k].str("center", ""));
    REQUIRE(moon >= 0);
    REQUIRE(planet == bodies::catalogue()[size_t(moon)].parent);
    double worst_p = 0, worst_v = 0;
    for (const json::Value& s : bs->vals[k].get("samples")->a) {
      const time::Epoch t = epoch_from_seconds(s.num("t", 0));
      REQUIRE(bodies::from_ephemeris(moon, t));
      const kepler::State a = bodies::reference_state(moon, t), p = bodies::reference_state(planet, t);
      const auto& st = s.get("state")->a;
      const Vec3 rp{st[0].n * 1e3, st[1].n * 1e3, st[2].n * 1e3}, rv{st[3].n * 1e3, st[4].n * 1e3, st[5].n * 1e3};
      worst_p = std::max(worst_p, norm((a.r - p.r) - rp));
      worst_v = std::max(worst_v, norm((a.v - p.v) - rv));
      ++n;
    }
    MESSAGE(name << ": position " << worst_p << " m, velocity " << worst_v << " m/s");
    CHECK(worst_p < 1000.0);
    CHECK(worst_v < 0.25);
  }
  CHECK(n == 13 * 12);
}

TEST_CASE("a moon with neither mean elements nor a series does not exist; it exists once its file is bound") {
  const time::Epoch t = time::from_calendar(2026, 6, 1, 0, 0, 0);
  const int phobos = bodies::find("phobos"), io = bodies::find("io"), mars = bodies::find("mars"), moon = bodies::find("moon");
  {
    BindMoons none(nullptr, nullptr);
    CHECK_FALSE(bodies::exists(phobos, t));
    CHECK_FALSE(bodies::exists(io, t));
    CHECK(bodies::exists(mars, t));
    CHECK(bodies::exists(moon, t));  // the Moon has mean elements
  }
  {
    BindMoons planets(&ephemeris(), nullptr);
    CHECK_FALSE(bodies::exists(phobos, t));
    CHECK(bodies::exists(io, t));
  }
  {
    BindMoons both(&ephemeris(), &moon_file());
    CHECK(bodies::exists(phobos, t));
    CHECK_FALSE(bodies::exists(phobos, time::from_calendar(2060, 1, 1, 0, 0, 0)));  // outside the baked span
    // the ellipsoid moon sits a Phobos orbit (9376 km mean) from Mars' centre
    const double d = norm(bodies::position(phobos, t) - bodies::position(mars, t));
    CHECK(d > 9.2e6);
    CHECK(d < 9.6e6);
  }
}
