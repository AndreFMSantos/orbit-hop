// N-body oracles: energy and angular momentum conservation, exact time reversal, the two-body problem against the analytic Kepler orbit, the
// history interpolation, and the divergence from DE441 (measured and printed: Newtonian point masses vs the real ephemeris).
#include <cmath>
#include <doctest/doctest.h>

#include "ohop/nbody.hpp"

using namespace ohop;

namespace {
eph::Ephemeris& ephem() {
  static eph::Ephemeris e;
  static bool loaded = false;
  if (!loaded) { std::string err; REQUIRE_MESSAGE(e.load(OHOP_EPH_FILE, &err), err); loaded = true; }
  return e;
}
struct Bind { explicit Bind(const eph::Ephemeris* e) { bodies::set_ephemeris(e); } ~Bind() { bodies::set_ephemeris(nullptr); } };
}  // namespace

TEST_CASE("two-body problem: the integrator reproduces the analytic Kepler orbit (e = 0.5, one revolution) to 1e-9 a") {
  const double gm_sun = 1.32712440041939e20, a = 1.496e11;
  const kepler::Elements el{a, 0.5, 0.3, 0.9, 1.7, 0.2};
  // a massless-ish test particle (GM ~ 0): put the Sun at rest at the origin
  const kepler::State s0 = kepler::state_from_elements(el, gm_sun, 0);
  nbody::State init{{Vec3{0, 0, 0}, s0.r}, {Vec3{0, 0, 0}, s0.v}};
  nbody::System sys({gm_sun, 1e-6}, init, time::Epoch{0, 0.0});
  const double T = 2 * M_PI * std::sqrt(a * a * a / gm_sun);
  sys.advance_to(time::advance(time::Epoch{0, 0.0}, T), 120.0);
  CHECK(norm(sys.state().r[1] - s0.r) / a < 1e-9);
  const kepler::State mid = kepler::state_from_elements(el, gm_sun, 0.37 * T);
  nbody::System sys2({gm_sun, 1e-6}, init, time::Epoch{0, 0.0});
  sys2.advance_to(time::advance(time::Epoch{0, 0.0}, 0.37 * T), 120.0);
  CHECK(norm(sys2.state().r[1] - mid.r) / a < 1e-9);
}

TEST_CASE("the solar system from DE441 states: energy and angular momentum drift over 100 days, and exact time reversal") {
  auto& e = ephem();
  Bind bind(&e);
  const time::Epoch t0 = time::from_calendar(2026, 1, 1, 0, 0, 0);
  nbody::System sys = nbody::System::from_catalogue(t0);
  const double E0 = sys.energy();
  const Vec3 L0 = sys.angular_momentum();
  const nbody::State s0 = sys.state();
  const time::Epoch t1 = time::advance(t0, 100 * 86400.0);
  sys.advance_to(t1, 30.0);
  const double dE = std::abs(sys.energy() / E0 - 1), dL = norm(sys.angular_momentum() - L0) / norm(L0);
  MESSAGE("100 days: relative energy drift " << dE << ", angular momentum " << dL);
  CHECK(dE < 1e-9);
  CHECK(dL < 1e-11);  // the J2 torque (fixed spin axes) changes L slightly; the J2 potential is included in the energy
  sys.advance_to(t0, 30.0);  // and back
  double worst = 0;
  for (size_t i = 0; i < s0.r.size(); ++i) worst = std::max(worst, norm(sys.state().r[i] - s0.r[i]));
  MESSAGE("time reversal: worst position error " << worst << " m");
  CHECK(worst < 100.0);      // metres, at distances up to 4.5e12 m (rounding, 1e-14 relative): reversibility
}

TEST_CASE("how far Newtonian point masses drift from DE441 over a year (measured, bounded)") {
  auto& e = ephem();
  Bind bind(&e);
  const time::Epoch t0 = time::from_calendar(2026, 1, 1, 0, 0, 0), t1 = time::from_calendar(2027, 1, 1, 0, 0, 0);
  nbody::System sys = nbody::System::from_catalogue(t0);
  sys.advance_to(t1, 30.0);
  const auto& cat = bodies::catalogue();
  for (size_t i = 1; i < cat.size(); ++i) {
    if (!sys.active(i)) continue;  // the v3 small moons, not bound here (no moons.obe): they take no part
    const double err = norm(sys.state().r[i] - bodies::state(int(i), t1).r);
    MESSAGE(cat[i].name << ": " << err / 1e3 << " km");
    // planets: relativity (Mercury perihelion 43 arcsec/century), asteroids, the Sun's quadrupole ... keep it inside a few thousand km per year
    CHECK(err < (cat[i].parent > 0 ? 2.0e8 : 2.0e7));  // moons are bounded loosely: unmodelled satellites and resonances
  }
}

TEST_CASE("history interpolation reproduces the integrator (cubic Hermite between 60 s states)") {
  auto& e = ephem();
  Bind bind(&e);
  const time::Epoch t0 = time::from_calendar(2026, 1, 1, 0, 0, 0);
  nbody::Run run(nbody::System::from_catalogue(t0));
  run.advance_to(time::advance(t0, 3600.0));
  const time::Epoch tq = time::advance(t0, 1234.5);   // between stored states
  nbody::System ref = nbody::System::from_catalogue(t0);
  ref.advance_to(tq, 30.0);
  double worst = 0;
  for (int i = 1; i < int(bodies::kCount); ++i) {
    if (!run.system().active(size_t(i))) continue;
    kepler::State s;
    REQUIRE(run.state(i, tq, s));
    worst = std::max(worst, norm(s.r - ref.state().r[size_t(i)]));
  }
  MESSAGE("worst interpolation error " << worst << " m");
  CHECK(worst < 1.0);
}

TEST_CASE("what if: a heavier Jupiter pulls Saturn and the Sun; the baseline matches the ephemeris-started run") {
  auto& e = ephem();
  Bind bind(&e);
  const time::Epoch t0 = time::from_calendar(2026, 1, 1, 0, 0, 0), t1 = time::advance(t0, 2 * 365.25 * 86400.0);
  std::vector<double> scale(bodies::kCount, 1.0);
  nbody::System base = nbody::System::from_catalogue(t0), heavy = nbody::System::from_catalogue(t0, [&] { auto s = scale; s[size_t(bodies::find("jupiter"))] = 100.0; return s; }());
  base.advance_to(t1, 60.0);
  heavy.advance_to(t1, 60.0);
  const size_t sat = size_t(bodies::find("saturn")), sun = 0;
  CHECK(norm(heavy.state().r[sat] - base.state().r[sat]) > 1e9);   // Saturn is dragged by more than a million km in two years
  CHECK(norm(heavy.state().r[sun] - base.state().r[sun]) > 1e9);   // and the Sun wobbles around a barycentre pulled towards Jupiter
}

TEST_CASE("run history: bounded however long the run, older queries counted only once it is full, 30 h covers the farthest sight") {
  auto& e = ephem();
  Bind bind(&e);
  const time::Epoch t0 = time::from_calendar(2030, 1, 1, 0, 0, 0);
  const double hist = 2 * 3600.0, cadence = 60.0;
  nbody::Run run(nbody::System::from_catalogue(t0), hist, cadence);
  kepler::State s;
  run.advance_to(time::advance(t0, 600.0));
  REQUIRE(run.state(5, time::advance(t0, -3600.0), s));  // before the start, while the history is still filling: not a clamp
  CHECK(run.clamped_queries() == 0);
  size_t biggest = 0;
  for (int i = 1; i <= 90; ++i) {  // 90 frames of 12 h (1 month/s at 60 fps): 45 days
    run.advance_to(time::advance(t0, i * 43200.0));
    biggest = std::max(biggest, run.history_size());
  }
  MESSAGE("history entries after 45 days: " << run.history_size() << " (largest " << biggest << ")");
  CHECK(biggest <= size_t(hist / cadence) + 2);
  CHECK(run.history_size() >= size_t(hist / cadence) - 1);
  REQUIRE(run.state(5, time::advance(run.time(), -0.5 * hist), s));  // inside: exact, not counted
  CHECK(run.clamped_queries() == 0);
  REQUIRE(run.state(5, time::advance(run.time(), -2 * hist), s));    // older than it holds: answered with the oldest state, and counted
  CHECK(run.clamped_queries() == 1);
  // the default history of the app (30 h) is as long as the light from 150 au (the distance limit) plus Pluto's aphelion (50 au) needs
  const double need = (150.0 + 50.0) * bodies::kAu / 299792458.0;
  MESSAGE("light time of 200 au: " << need / 3600 << " h");
  CHECK(need < 30.0 * 3600.0);
}

// v3: with the small moons' file bound every one of the 31 bodies takes part (Phobos' 7.7 h orbit with 30 s steps)
TEST_CASE("with the small moons: energy over 10 days, and their divergence from the ephemeris over 10 days (measured, bounded)") {
  static eph::Ephemeris m;
  std::string err;
  REQUIRE_MESSAGE(m.load(OHOP_MOONS_FILE, &err), err);
  auto& e = ephem();
  Bind bind(&e);
  bodies::set_moon_ephemeris(&m);
  const time::Epoch t0 = time::from_calendar(2026, 1, 1, 0, 0, 0), t1 = time::advance(t0, 10 * 86400.0);
  nbody::System sys = nbody::System::from_catalogue(t0);
  for (size_t i = 0; i < bodies::kCount; ++i) CHECK(sys.active(i));
  const double E0 = sys.energy();
  sys.advance_to(t1, 30.0);
  const double dE = std::abs(sys.energy() / E0 - 1);
  MESSAGE("10 days, 31 bodies: relative energy drift " << dE);
  CHECK(dE < 1e-9);
  for (const char* name : {"phobos", "deimos", "mimas", "enceladus", "tethys", "dione", "rhea", "iapetus", "miranda", "ariel", "umbriel", "titania", "oberon"}) {
    const int i = bodies::find(name), p = bodies::catalogue()[size_t(i)].parent;
    const double d = norm((sys.state().r[size_t(i)] - sys.state().r[size_t(p)]) - (bodies::state(i, t1).r - bodies::state(p, t1).r));
    MESSAGE(std::string(name) << ": " << d / 1e3 << " km from the ephemeris after 10 days (relative to its planet)");
    CHECK(d < 2.0e6);  // point masses plus J2: the resonances and the planets' higher harmonics are not modelled
  }
  bodies::set_moon_ephemeris(nullptr);
}

// v3: Mars made 100 times heavier. Phobos and Deimos keep their real speeds, far below the new circular speed, and fall almost straight in (with point
// masses Phobos would pass 47 km from the centre at ~430 km/s and be flung out of the solar system). They merge into Mars instead: momentum is
// conserved, they ride on it afterwards, and nothing is thrown away.
TEST_CASE("what if: a moon that falls into its planet merges with it instead of being flung out") {
  static eph::Ephemeris m;
  std::string err;
  REQUIRE_MESSAGE(m.load(OHOP_MOONS_FILE, &err), err);
  auto& e = ephem();
  Bind bind(&e);
  bodies::set_moon_ephemeris(&m);
  const time::Epoch t0 = time::from_calendar(2026, 1, 1, 0, 0, 0);
  std::vector<double> scale(bodies::kCount, 1.0);
  const int mars = bodies::find("mars"), phobos = bodies::find("phobos"), deimos = bodies::find("deimos");
  scale[size_t(mars)] = 100.0;
  nbody::System sys = nbody::System::from_catalogue(t0, scale);
  auto momentum = [&]() { Vec3 p{0, 0, 0}; for (size_t i = 0; i < bodies::kCount; ++i) if (sys.active(i)) p = p + (bodies::catalogue()[i].gm * scale[i]) * sys.state().v[i]; return p; };
  const Vec3 p0 = momentum();
  sys.advance_to(time::advance(t0, 86400.0), 30.0);
  REQUIRE(sys.merges().size() == 2);
  for (const nbody::Merge& mg : sys.merges()) {
    CHECK(mg.into == mars);
    CHECK((mg.body == phobos || mg.body == deimos));
    MESSAGE(bodies::catalogue()[size_t(mg.body)].name << " fell into Mars after " << time::diff(mg.t, t0) << " s");
  }
  CHECK_FALSE(sys.active(size_t(phobos)));
  CHECK_FALSE(sys.active(size_t(deimos)));
  CHECK(norm(sys.state().r[size_t(phobos)] - sys.state().r[size_t(mars)]) == 0.0);  // it rides on Mars
  const Vec3 p1 = momentum();  // Mars now carries their mass: the same sum with the merged masses moved to Mars
  Vec3 pm{0, 0, 0};
  for (size_t i = 0; i < bodies::kCount; ++i) if (sys.active(i)) pm = pm + (i == size_t(mars) ? (bodies::catalogue()[i].gm * 100.0 + bodies::catalogue()[size_t(phobos)].gm + bodies::catalogue()[size_t(deimos)].gm) : bodies::catalogue()[i].gm * scale[i]) * sys.state().v[i];
  (void)p1;
  MESSAGE("momentum change " << norm(pm - p0) / norm(p0));
  CHECK(norm(pm - p0) / norm(p0) < 1e-12);
  // the real masses: no contact at all over 100 days
  nbody::System real = nbody::System::from_catalogue(t0);
  real.advance_to(time::advance(t0, 100 * 86400.0), 30.0);
  CHECK(real.merges().empty());
  bodies::set_moon_ephemeris(nullptr);
}
