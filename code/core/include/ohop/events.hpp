#pragma once
// The flybys one can jump to: the closest approaches measured on the baked data (TDB), checked against NASA's pages in tests/test_probes.cpp.
#include <cstdio>
#include <span>
#include <string>
#include <string_view>

#include "bodies.hpp"
#include "probes.hpp"
#include "timebase.hpp"

namespace ohop::events {

struct Event {
  std::string_view title;
  int probe;              // index in probes::catalogue()
  std::string_view body;  // the planet met
  int year, month, day, hour, minute;
  time::Epoch when() const { return time::from_calendar(year, month, day, hour, minute, 0); }
};

inline std::span<const Event> all() {
  static constexpr Event e[] = {
      {"Voyager 1 at Jupiter (1979)", 0, "jupiter", 1979, 3, 5, 12, 5},  {"Voyager 2 at Jupiter (1979)", 1, "jupiter", 1979, 7, 9, 22, 30},
      {"Voyager 1 at Saturn (1980)", 0, "saturn", 1980, 11, 12, 23, 46}, {"Voyager 2 at Saturn (1981)", 1, "saturn", 1981, 8, 26, 3, 25},
      {"Voyager 2 at Uranus (1986)", 1, "uranus", 1986, 1, 24, 18, 0},   {"Voyager 2 at Neptune (1989)", 1, "neptune", 1989, 8, 25, 3, 57},
      {"New Horizons at Jupiter (2007)", 2, "jupiter", 2007, 2, 28, 5, 45}, {"New Horizons at Pluto (2015)", 2, "pluto", 2015, 7, 14, 11, 50}};
  return e;
}

}  // namespace ohop::events

namespace ohop {

// Why probe p cannot be shown at time t, in words for the user; "" if it can
inline std::string probe_unavailable(int p, const time::Epoch& t) {
  const probes::Probes* data = probes::active();
  if (!data) return "no probe data: run code/tools/fetch_data.sh";
  const auto day = [](const time::Epoch& e) {
    const time::Calendar c = time::to_calendar(e);
    char b[16];
    std::snprintf(b, sizeof b, "%04d-%02d-%02d", c.year, c.month, c.day);
    return std::string(b);
  };
  if (time::diff(t, data->first(p)) < 0) return "data starts " + day(data->first(p));
  if (time::diff(data->last(p), t) < 0) return "data ends " + day(data->last(p));
  return "";
}

// Why a flyby cannot be jumped to (no probe data, or a body ephemeris that does not reach back to it); "" if it can
inline std::string event_unavailable(const events::Event& e) {
  if (const std::string why = probe_unavailable(e.probe, e.when()); !why.empty()) return why;
  if (!bodies::ephemeris() || !bodies::ephemeris()->covers(e.when())) return "the planet data does not reach that date: run code/tools/fetch_data.sh";
  return "";
}

}  // namespace ohop
