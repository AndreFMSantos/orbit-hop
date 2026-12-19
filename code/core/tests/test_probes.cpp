// Oracles for the probe file. Needs data/ephemeris/{orbit-hop,probes}.obe.
//  - Horizons states at times that are not fit nodes (fixtures/horizons_probes.json): 1 km near flybys and launch, 10 km in cruise
//  - closest approaches against NASA's mission pages (science.nasa.gov/mission/voyager/voyager-1/, .../voyager-2/, .../new-horizons/, read 2026-12-07)
#include <cmath>
#include <fstream>
#include <sstream>
#include <doctest/doctest.h>

#include "ohop/bodies.hpp"
#include "ohop/json.hpp"
#include "ohop/probes.hpp"

using namespace ohop;

namespace {
const eph::Ephemeris& planets();

const probes::Probes& data() {
  static probes::Probes p;
  if (!p.loaded()) {
    std::string err;
    REQUIRE_MESSAGE(p.load(OHOP_PROBES_FILE, &err), err << " -- bake it with: uv run tools/bake_ephemeris.py bake_probes");
    p.set_planets(&planets());
  }
  return p;
}
const eph::Ephemeris& planets() {
  static eph::Ephemeris e;
  static bool ok = e.load(OHOP_EPH_FILE);
  REQUIRE(ok);
  return e;
}
int probe_index(const std::string& key) {
  for (size_t i = 0; i < probes::catalogue().size(); ++i)
    if (probes::catalogue()[i].key == key) return int(i);
  return -1;
}
double range(int probe, const char* body, const time::Epoch& t) {
  kepler::State a, b;
  REQUIRE(data().state(probe, t, a));
  REQUIRE(planets().state(planets().index(body), t, b));
  return norm(a.r - b.r);
}
}  // namespace

TEST_CASE("probe states match Horizons: 1 km near flybys and launch, 10 km in cruise") {
  std::ifstream f(OHOP_FIXTURE_DIR "/horizons_probes.json");
  REQUIRE_MESSAGE(bool(f), "missing fixtures (uv run tools/bake_ephemeris.py fixtures_probes)");
  std::stringstream ss;
  ss << f.rdbuf();
  json::Value fx;
  std::string err;
  REQUIRE_MESSAGE(json::parse(ss.str(), fx, err), err);
  const json::Value* ps = fx.get("probes");
  REQUIRE(ps);
  REQUIRE(ps->keys.size() == 5);
  for (size_t k = 0; k < ps->keys.size(); ++k) {
    const int p = probe_index(ps->keys[k]);
    REQUIRE(p >= 0);
    double near = 0, cruise = 0;
    for (const json::Value& s : ps->vals[k].get("samples")->a) {
      const double sec = s.num("t", 0), w = std::floor(sec);
      kepler::State got;
      REQUIRE(data().state(p, time::Epoch{int64_t(w), sec - w}, got));
      const auto& st = s.get("state")->a;
      Vec3 want{st[0].n * 1e3, st[1].n * 1e3, st[2].n * 1e3};
      if (const json::Value* body = s.get("body")) {  // given about the planet: put it about OUR planet
        kepler::State b;
        REQUIRE(planets().state(planets().index(body->s), time::Epoch{int64_t(w), sec - w}, b));
        want = want + b.r;
      }
      const double e = norm(got.r - want);
      double& worst = s.num("near", 0) > 0 ? near : cruise;
      worst = std::max(worst, e);
    }
    MESSAGE(ps->keys[k] << ": near " << near << " m, cruise " << cruise << " m");
    CHECK(near < 1000.0);
    CHECK(cruise < 10000.0);
  }
}

TEST_CASE("probes never extrapolate") {
  for (int p = 0; p < 5; ++p) {
    kepler::State s;
    CHECK(data().state(p, data().first(p), s));
    CHECK(data().state(p, data().last(p), s));
    CHECK_FALSE(data().state(p, time::advance(data().first(p), -1.0), s));
    CHECK_FALSE(data().state(p, time::advance(data().last(p), 1.0), s));
  }
  CHECK(time::to_calendar(data().first(probe_index("voyager2"))).year == 1977);
  CHECK(time::to_calendar(data().last(probe_index("voyager1"))).year >= 2039);
  CHECK(time::to_calendar(data().last(probe_index("parker"))).year <= 2030);
}

TEST_CASE("probe tracks are continuous: no step where the flyby windows fade in and out") {
  for (int p = 0; p < 5; ++p) {
    double worst = 0;
    const double span = time::diff(data().last(p), data().first(p));
    for (double t = 40 * 86400.0; t + 3600 < std::min(span, 13 * 365.25 * 86400.0); t += 3600) {  // every hour: all the flybys are in the first 13 years
      kepler::State a, b;
      REQUIRE(data().state(p, time::advance(data().first(p), t), a));
      REQUIRE(data().state(p, time::advance(data().first(p), t + 1.0), b));
      worst = std::max(worst, norm(b.r - a.r - a.v) );
    }
    INFO(probes::catalogue()[size_t(p)].key);
    CHECK(worst < 1000.0);
  }
}

TEST_CASE("closest approaches agree with NASA's mission pages") {
  struct Flyby { const char* probe; const char* body; int y, mo, d, h, mi; bool time_ok; double altitude_km, radius_km, tol; };
  // altitude above radius_km; tolerance as a fraction. Two page values are not used: Voyager 2's Saturn time (page 01:21 UT, Horizons 03:25) and the
  // New Horizons Pluto distance (page "4,800 miles (7,800 km)", the units look swapped; Horizons gives 12,492 km).
  const Flyby all[] = {{"voyager1", "jupiter", 1979, 3, 5, 12, 5, true, 280000, 71492, 0.02},
                       {"voyager1", "saturn", 1980, 11, 12, 23, 46, true, 126000, 60268, 0.02},
                       {"voyager2", "jupiter", 1979, 7, 9, 22, 29, true, 645000, 71492, 0.02},
                       {"voyager2", "saturn", 1981, 8, 26, 3, 25, false, 101000, 60268, 0.02},
                       {"voyager2", "uranus", 1986, 1, 24, 17, 59, true, 81500, 25559, 0.02},
                       {"voyager2", "neptune", 1989, 8, 25, 3, 56, true, 4800, 24341, 0.04},
                       {"newhorizons", "jupiter", 2007, 2, 28, 5, 43, true, 0, 71492, 0},
                       {"newhorizons", "pluto", 2015, 7, 14, 11, 49, true, 0, 1188.3, 0}};
  for (const Flyby& f : all) {
    const int p = probe_index(f.probe);
    const time::Epoch mid = time::from_calendar(f.y, f.mo, f.d, f.h, f.mi, 0);
    double best = 1e30, when = 0;
    for (double dt = -43200; dt <= 43200; dt += 30) {
      const double r = range(p, f.body, time::advance(mid, dt));
      if (r < best) { best = r; when = dt; }
    }
    INFO(f.probe << " at " << f.body << ": " << best / 1000 << " km from the centre, " << when << " s from the page time");
    MESSAGE(f.probe << " " << f.body << " " << best / 1000 - f.radius_km << " km altitude, " << when << " s");
    if (f.time_ok) CHECK(std::abs(when) <= 300);
    if (f.altitude_km > 0) CHECK(std::abs(best / 1000 - f.radius_km - f.altitude_km) <= f.tol * f.altitude_km);
  }
}
