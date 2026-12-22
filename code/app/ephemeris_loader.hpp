#pragma once
// Loads the baked JPL Horizons ephemeris (data/ephemeris/orbit-hop.obe, built by tools/bake_ephemeris.py) and binds it to the catalogue, and the
// small moons' file (moons.obe, v3) next to it. Without the first the app falls back to the mean-element orbits of P2; without the second the 13 small
// moons (Phobos, Deimos, Saturn's and Uranus' mid-sized moons) do not exist and are not drawn.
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
    report_missing_data("ephemeris", err, "using approximate mean-element orbits, without the small moons or the probes");
    bodies::set_ephemeris(nullptr);
    return false;
  }
  bodies::set_ephemeris(&e);
  static eph::Ephemeris moons;
  std::string merr;
  if (moons.load(data_path("ephemeris/moons.obe"), &merr)) {
    bodies::set_moon_ephemeris(&moons);
  } else {
    report_missing_data("small-moon ephemeris", merr, "Phobos, Deimos and the moons of Saturn and Uranus other than Titan are not shown");
    bodies::set_moon_ephemeris(nullptr);
  }
  static probes::Probes pr;
  std::string perr;
  if (pr.load(data_path("ephemeris/probes.obe"), &perr)) {
    pr.set_planets(&e);
    probes::set_active(&pr);
  } else {
    report_missing_data("probe data", perr, "probes are not shown");
    probes::set_active(nullptr);
  }
  const auto b = time::to_calendar(e.begin()), t = time::to_calendar(e.end());
  std::fprintf(stderr, "ephemeris: %zu bodies, %04d-%02d-%02d to %04d-%02d-%02d (JPL Horizons, DE441)\n", e.size(), b.year, b.month, b.day, t.year, t.month, t.day);
  return true;
}

}  // namespace ohop
