// Oracles for the epoch type: calendar <-> seconds past J2000 (expected values from Python's datetime, an independent implementation),
// and the precision of long accumulations.
#include <doctest/doctest.h>

#include "ohop/timebase.hpp"

using namespace ohop;

TEST_CASE("J2000 is 2000-01-01 12:00:00 and calendar dates map to the expected seconds") {
  CHECK(time::from_calendar(2000, 1, 1, 12, 0, 0).seconds() == 0.0);
  struct C { int y, mo, d, h, mi; double s; long long expect; };
  const C cases[] = {{2026, 11, 23, 0, 0, 0, 848664000}, {2000, 2, 29, 18, 30, 15, 5121015}, {1999, 12, 31, 23, 59, 59, -43201},
                     {2100, 3, 1, 0, 0, 0, 3160814400}, {1900, 3, 1, 12, 0, 0, -3150576000}, {2020, 2, 29, 12, 0, 0, 636249600}};
  for (const C& c : cases) {
    const auto e = time::from_calendar(c.y, c.mo, c.d, c.h, c.mi, c.s);
    CHECK(e.sec == c.expect);
    CHECK(e.frac == 0.0);
  }
}

TEST_CASE("calendar round trip, including fractions of a second and a leap day") {
  const auto e = time::from_calendar(2024, 2, 29, 23, 59, 58.25);
  const auto c = time::to_calendar(e);
  CHECK(c.year == 2024); CHECK(c.month == 2); CHECK(c.day == 29); CHECK(c.hour == 23); CHECK(c.minute == 59);
  CHECK(c.second == doctest::Approx(58.25).epsilon(1e-12));
  const auto c2 = time::to_calendar(time::from_calendar(1999, 12, 31, 0, 0, 0));
  CHECK(c2.year == 1999); CHECK(c2.month == 12); CHECK(c2.day == 31); CHECK(c2.hour == 0);
}

TEST_CASE("one million additions of 1 ms stay within 1e-9 s (a plain double at this epoch is off by ~1e-5 s)") {
  auto e = time::from_calendar(2026, 11, 23, 0, 0, 0);
  const auto e0 = e;
  double naive = 848664000.0;
  for (int i = 0; i < 1000000; ++i) { e = time::advance(e, 1e-3); naive += 1e-3; }
  CHECK(std::abs(time::diff(e, e0) - 1000.0) < 1e-9);
  CHECK(std::abs(naive - 848664000.0 - 1000.0) > 1e-8);  // documents why the split representation exists
  CHECK(e.frac >= 0.0); CHECK(e.frac < 1.0);
}

TEST_CASE("advance normalises negative steps; diff is exact for large separations") {
  const auto a = time::from_calendar(2026, 1, 1, 0, 0, 0);
  const auto b = time::advance(a, -0.25);
  CHECK(b.sec == a.sec - 1);
  CHECK(b.frac == doctest::Approx(0.75));
  CHECK(time::diff(a, b) == doctest::Approx(0.25).epsilon(1e-12));
  CHECK(time::diff(time::from_calendar(2100, 1, 1, 0, 0, 0), time::from_calendar(1900, 1, 1, 0, 0, 0)) == 73049.0 * 86400.0);  // days from Python datetime
}
