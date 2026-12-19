// The "jump to" list must be the closest approaches of the baked data.
#include <cmath>
#include <doctest/doctest.h>

#include "ohop/events.hpp"
#include "ohop/probes.hpp"

using namespace ohop;

TEST_CASE("events are the closest approaches, to a minute") {
  eph::Ephemeris planets;
  probes::Probes p;
  REQUIRE(planets.load(OHOP_EPH_FILE));
  REQUIRE(p.load(OHOP_PROBES_FILE));
  p.set_planets(&planets);
  CHECK(events::all().size() == 8);
  for (const events::Event& e : events::all()) {
    double best = 1e30, at = 0;
    for (double dt = -7200; dt <= 7200; dt += 5) {
      const time::Epoch t = time::advance(e.when(), dt);
      kepler::State a, b;
      REQUIRE(p.state(e.probe, t, a));
      REQUIRE(planets.state(planets.index(e.body), t, b));
      if (const double r = norm(a.r - b.r); r < best) { best = r; at = dt; }
    }
    INFO(e.title << ": minimum " << at << " s from the listed time");
    CHECK(std::abs(at) <= 60);
  }
}
