#pragma once
// Loads the baked JPL Horizons ephemeris (data/ephemeris/orbit-hop.obe, built by tools/bake_ephemeris.py) and binds it to the catalogue.
// Without it the app falls back to the mean-element orbits of P2 (and the moons that have no elements stay on their planet).
#include <cstdio>
#include <string>

#include "data_dir.hpp"
#include "ohop/bodies.hpp"
#include "ohop/probes.hpp"
#include "tle_loader.hpp"

namespace ohop {

inline bool try_load_ephemeris() {
  load_satellites();
  static eph::Ephemeris e;
  std::string err;
  if (!e.load(data_path("ephemeris/orbit-hop.obe"), &err)) {
    std::fprintf(stderr, "no ephemeris (%s); using mean-element orbits. Build it with: uv run tools/bake_ephemeris.py bake\n", err.c_str());
    bodies::set_ephemeris(nullptr);
    return false;
  }
  bodies::set_ephemeris(&e);
  static probes::Probes pr;
  std::string perr;
  if (pr.load(data_path("ephemeris/probes.obe"), &perr)) {
    pr.set_planets(&e);
    probes::set_active(&pr);
  } else {
    std::fprintf(stderr, "no probe data (%s); probes are not shown. Get it with: code/tools/fetch_data.sh\n", perr.c_str());
    probes::set_active(nullptr);
  }
  const auto b = time::to_calendar(e.begin()), t = time::to_calendar(e.end());
  std::fprintf(stderr, "ephemeris: %zu bodies, %04d-%02d-%02d to %04d-%02d-%02d (JPL Horizons, DE441)\n", e.size(), b.year, b.month, b.day, t.year, t.month, t.day);
  return true;
}

}  // namespace ohop
