#include <cmath>
#include <doctest/doctest.h>

#include "ohop/bodies.hpp"
#include "ohop/satellites.hpp"

using namespace ohop;

TEST_CASE("TLE parsing handles ISS and Hubble formats") {
  satellites::Tle tle;
  const bool ok = satellites::parse_tle_lines(
      "1 25544U 98067A   26343.45425970  .00007517  00000+0  14046-3 0  9991\r",
      "2 25544  51.6297 152.6799 0007265 111.3594 248.8170 15.49804472598922\r",
      tle);
  REQUIRE(ok);
  CHECK(tle.norad_id == 25544);
  CHECK(tle.bstar == doctest::Approx(0.14046e-3).epsilon(1e-6));
  CHECK(tle.ecco == doctest::Approx(0.0007265).epsilon(1e-6));
  CHECK(tle.inclo * 180.0 / 3.14159265358979323846 == doctest::Approx(51.6297).epsilon(1e-6));

  satellites::Tle zero_bstar;
  REQUIRE(satellites::parse_tle_lines(
      "1 20580U 90037B   26343.09162096  .00006860  00000+0 -20448-3 0  9995",
      "2 20580  28.4749 323.5450 0001773 292.4776  67.5633 15.32566167815419",
      zero_bstar));
  CHECK(zero_bstar.bstar == doctest::Approx(-0.20448e-3).epsilon(1e-6));
  const time::Calendar c = time::to_calendar(tle.epoch);
  CHECK(c.year == 2026);
  CHECK(c.month == 12);
}

TEST_CASE("SGP4 ISS and Hubble near-Earth orbits are physically accurate") {
  satellites::Satellites sats;
  const double R_earth_km = 6378.137;
  const double expected_alt_lo[2] = {380.0, 450.0};
  const double expected_alt_hi[2] = {460.0, 580.0};
  const double expected_inc[2] = {51.6297, 28.4749};

  for (int k = 0; k < 2; ++k) {
    const time::Epoch e0 = sats.tle_epoch(k);
    for (double dt : {0.0, 2700.0, 86400.0}) {
      kepler::State st;
      bool approx = true;
      REQUIRE(sats.state_geocentric(k, time::advance(e0, dt), st, &approx));
      CHECK_FALSE(approx);
      const double alt_km = norm(st.r) / 1000.0 - R_earth_km;
      const double spd_kms = norm(st.v) / 1000.0;
      CHECK(alt_km >= expected_alt_lo[k]);
      CHECK(alt_km <= expected_alt_hi[k]);
      CHECK(spd_kms >= 7.4);
      CHECK(spd_kms <= 7.9);
      const Vec3 h = cross(st.r, st.v);
      const double inc_deg = std::acos(std::clamp(h.z / norm(h), -1.0, 1.0)) * 180.0 / 3.14159265358979323846;
      CHECK(inc_deg == doctest::Approx(expected_inc[k]).epsilon(0.5));
    }
    const double p_min = sats.period_seconds(k) / 60.0;
    CHECK(p_min >= 90.0);
    CHECK(p_min <= 98.0);
  }
}

TEST_CASE("Far-from-epoch J2 fallback stays valid and pre-launch dates return false") {
  satellites::Satellites sats;
  kepler::State dummy;
  CHECK_FALSE(sats.state_geocentric(0, time::from_calendar(1995, 1, 1, 0, 0, 0.0), dummy));
  CHECK_FALSE(sats.state_geocentric(1, time::from_calendar(1989, 1, 1, 0, 0, 0.0), dummy));

  const time::Epoch past = time::from_calendar(2005, 6, 1, 12, 0, 0.0);
  const time::Epoch future = time::from_calendar(2035, 6, 1, 12, 0, 0.0);
  for (int k = 0; k < 2; ++k) {
    for (const time::Epoch& e : {past, future}) {
      kepler::State st;
      bool approx = false;
      REQUIRE(sats.state_geocentric(k, e, st, &approx));
      CHECK(approx);
      const double alt_km = norm(st.r) / 1000.0 - 6378.137;
      const double spd_kms = norm(st.v) / 1000.0;
      CHECK(alt_km >= 350.0);
      CHECK(alt_km <= 620.0);
      CHECK(spd_kms >= 7.3);
      CHECK(spd_kms <= 8.0);
    }
  }
}

TEST_CASE("Satellite trajectory is continuous over a full orbit") {
  satellites::Satellites sats;
  const time::Epoch e0 = sats.tle_epoch(0);
  kepler::State prev;
  REQUIRE(sats.state_geocentric(0, e0, prev));
  for (int m = 1; m <= 95; ++m) {
    kepler::State cur;
    REQUIRE(sats.state_geocentric(0, time::advance(e0, 60.0 * m), cur));
    const double step_km = norm(cur.r - prev.r) / 1000.0;
    CHECK(step_km > 400.0);
    CHECK(step_km < 480.0);
    prev = cur;
  }
}

TEST_CASE("satellites::find returns the catalogue index of a key, -1 for an unknown one") {
  CHECK(ohop::satellites::find("iss") == 0);
  CHECK(ohop::satellites::find("hubble") == 1);
  CHECK(ohop::satellites::find("tiangong") == -1);
  CHECK(ohop::satellites::find("") == -1);
}
