// Surface textures of the moons and dwarf planets (data/textures/4k_*.jpg, made by tools/make_textures.py from USGS/NASA mosaics).
// What is checked, for every body: the map loads at 4096 x 2048 and has no black holes (unmapped areas are filled), and the map is oriented the way
// the shader reads it (u = 0.5 + lon_east / 360, v = 0.5 - lat / 180): known surface features sit where the IAU longitude/latitude say they do.
// Mirrored (east <-> west), 180-degree shifted and upside-down copies of the same map must FAIL the feature checks: a mutation test of the test itself.
// Feature positions (planetocentric east-positive longitude; the literature gives west longitudes for most of them, converted here):
//   Io Pele 255 W, -19; Europa leading side 90 W / trailing side 270 W; Ganymede Galileo Regio 140 W, 25 N and Tros 28 W, 11 N;
//   Callisto Valhalla 56 W, 15 N and Asgard 140 W, 32 N; Titan Xanadu 100 W, -10 and Belet 255 W, 6 N (dark sand sea);
//   Pluto Sputnik Planitia 178 E, 20 N and Cthulhu Macula 120 E, -15; Charon Mordor Macula at the north pole.
// Data coverage (the sharp, high-resolution part of a mosaic is the hemisphere the spacecraft saw, centred on the sub-spacecraft longitude that
// JPL Horizons gives): Pluto 160-175 E (New Horizons, 14 Jul 2015), Charon about 345 E = -15 (same flyby), Triton 8-65 E (Voyager 2, 25 Aug 1989).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include <doctest/doctest.h>

#include "ohop/bodies.hpp"
#include "ohop/surface.hpp"

using namespace ohop;

namespace {

constexpr double kDeg = 3.14159265358979323846 / 180.0;

struct Lum {
  int w = 0, h = 0;
  std::vector<float> l, r, b;  // linear Rec.709 luminance, red and blue
  double mean = 0, mean_r = 0, mean_b = 0;
};

Lum make_lum(const surface::Loaded& t) {
  Lum o;
  o.w = t.map.w; o.h = t.map.h;
  const size_t n = size_t(o.w) * size_t(o.h);
  o.l.resize(n); o.r.resize(n); o.b.resize(n);
  for (size_t i = 0; i < n; ++i) {
    const float R = sky::half_to_float(t.map.rgb[3 * i]), G = sky::half_to_float(t.map.rgb[3 * i + 1]), B = sky::half_to_float(t.map.rgb[3 * i + 2]);
    o.l[i] = 0.2126f * R + 0.7152f * G + 0.0722f * B;
    o.r[i] = R; o.b[i] = B;
    o.mean += o.l[i]; o.mean_r += R; o.mean_b += B;
  }
  o.mean /= double(n); o.mean_r /= double(n); o.mean_b /= double(n);
  return o;
}

// the same map mirrored east <-> west, rolled by half a turn, or flipped north <-> south
Lum mutate(const Lum& s, int kind) {
  Lum o = s;
  for (int y = 0; y < s.h; ++y)
    for (int x = 0; x < s.w; ++x) {
      int sx = x, sy = y;
      if (kind == 0) sx = s.w - 1 - x;
      else if (kind == 1) sx = (x + s.w / 2) % s.w;
      else sy = s.h - 1 - y;
      const size_t d = size_t(y) * size_t(s.w) + size_t(x), q = size_t(sy) * size_t(s.w) + size_t(sx);
      o.l[d] = s.l[q]; o.r[d] = s.r[q]; o.b[d] = s.b[q];
    }
  return o;
}
const char* kMutation[3] = {"mirrored east-west", "shifted by 180 deg", "flipped north-south"};

// mean of `field` over the disc of angular radius r_deg around (lon, lat) in degrees (great-circle distance), wrapping in longitude.
// With detail = true: the mean absolute difference to the next texel to the east instead (high-frequency content, 0 for a smooth fill).
double disc(const Lum& m, const std::vector<float>& field, double lon, double lat, double r_deg, bool detail = false) {
  double sum = 0;
  size_t cnt = 0;
  const double la0 = lat * kDeg, lo0 = lon * kDeg, rr = r_deg * kDeg;
  for (int y = 0; y < m.h; ++y) {
    const double la = (90.0 - (y + 0.5) * 180.0 / m.h) * kDeg;
    if (std::abs(la - la0) > rr) continue;
    for (int x = 0; x < m.w; ++x) {
      const double lo = ((x + 0.5) * 360.0 / m.w - 180.0) * kDeg;
      const double c = std::sin(la) * std::sin(la0) + std::cos(la) * std::cos(la0) * std::cos(lo - lo0);
      if (std::acos(std::clamp(c, -1.0, 1.0)) > rr) continue;
      const size_t i = size_t(y) * size_t(m.w) + size_t(x);
      sum += detail ? std::abs(field[i] - field[size_t(y) * size_t(m.w) + size_t((x + 1) % m.w)]) : field[i];
      ++cnt;
    }
  }
  return cnt ? sum / double(cnt) : 0;
}

struct Check {
  enum Kind { Bright, Dark, Red, Sharper } kind;
  double lon, lat, r;   // the feature (Sharper: the sharp place)
  double k;             // Bright: >= k x mean; Dark: <= k x mean; Red: R/B >= k x global R/B; Sharper: detail ratio against (lon2, lat2) >= k
  double lon2 = 0, lat2 = 0;
};

bool passes(const Lum& m, const Check& c) {
  switch (c.kind) {
    case Check::Bright: return disc(m, m.l, c.lon, c.lat, c.r) >= c.k * m.mean;
    case Check::Dark: return disc(m, m.l, c.lon, c.lat, c.r) <= c.k * m.mean;
    case Check::Red: return disc(m, m.r, c.lon, c.lat, c.r) / disc(m, m.b, c.lon, c.lat, c.r) >= c.k * (m.mean_r / m.mean_b);
    case Check::Sharper: {
      const double a = disc(m, m.l, c.lon, c.lat, c.r, true), b = disc(m, m.l, c.lon2, c.lat2, c.r, true);
      return a >= c.k * std::max(b, 1e-6);
    }
  }
  return false;
}

struct Case {
  const char* body;
  std::vector<Check> checks;
};

const std::vector<Case>& cases() {
  using K = Check;
  static const std::vector<Case> c = {
      {"io", {{K::Dark, 105, -19, 1.0, 0.75}, {K::Red, 105, -19, 8.0, 1.25}}},
      {"europa", {{K::Dark, 90, 0, 30, 0.8}, {K::Bright, -90, 0, 30, 1.1}}},
      {"ganymede", {{K::Dark, -140, 25, 10, 0.5}, {K::Bright, -28, 11, 1.5, 2.0}}},
      {"callisto", {{K::Bright, -56, 15, 4, 1.4}, {K::Bright, -140, 32, 2, 2.0}}},
      {"titan", {{K::Bright, -100, -10, 8, 1.4}, {K::Dark, 105, 6, 8, 0.4}}},
      {"pluto", {{K::Bright, 178, 20, 8, 1.8}, {K::Dark, 120, -15, 8, 0.15}, {K::Sharper, 180, 10, 30, 5.0, 0, 10}}},
      {"charon", {{K::Dark, 0, 85, 5, 0.4}, {K::Sharper, 0, 10, 30, 8.0, 180, 10}}},
      {"triton", {{K::Sharper, 70, 0, 10, 3.0, -80, 0}, {K::Sharper, 10, 20, 20, 10.0, -150, 20}, {K::Sharper, 70, -20, 6, 8.0, 70, 30}}},
  };
  return c;
}

}  // namespace

TEST_CASE("every body of the catalogue has a surface map file name") {
  for (const auto& b : bodies::catalogue()) CHECK_MESSAGE(surface::texture_file(b.name) != nullptr, std::string(b.name));
  CHECK(surface::texture_file("phobos") == nullptr);  // Phobos and Deimos are not in the catalogue and have no map
}

TEST_CASE("moon and dwarf-planet maps: complete, oriented as the shader reads them, and the checks fail on mirrored, shifted and upside-down copies") {
  const std::string dir = OHOP_TEXTURE_DIR;
  for (const Case& cs : cases()) {
    const char* file = surface::texture_file(cs.body);
    REQUIRE_MESSAGE(file != nullptr, cs.body);
    surface::Loaded t;
    std::string err;
    REQUIRE_MESSAGE(surface::load(dir + "/" + file, 0, t, &err), err << " (run tools/fetch_textures.sh)");
    CHECK_MESSAGE(t.map.w == 4096, cs.body);
    CHECK_MESSAGE(t.map.h == 2048, cs.body);
    const Lum m = make_lum(t);
    // no black holes: unmapped polar caps and hemispheres were filled with the mapped colour (a few really black texels, shadows, are fine)
    size_t dark = 0;
    for (float v : m.l) dark += v < 1e-4f;
    const double frac = double(dark) / double(m.l.size());
    CHECK_MESSAGE(frac < 0.003, std::string(cs.body) << ": " << 100 * frac << " % of the texels are black");
    CHECK_MESSAGE(m.mean > 0.02, std::string(cs.body) << ": mean luminance " << m.mean);
    for (const Check& c : cs.checks) CHECK_MESSAGE(passes(m, c), std::string(cs.body) << ": feature check at lon " << c.lon << " lat " << c.lat << " fails");
    // mutation: each wrong orientation must be caught by at least one check
    const unsigned skip = std::string(cs.body) == "charon" ? 1u : std::string(cs.body) == "europa" ? 4u : 0u;  // symmetric checks cannot see that mutation
    for (int kind = 0; kind < 3; ++kind) {
      if (skip >> kind & 1u) continue;
      const Lum bad = mutate(m, kind);
      int failed = 0;
      for (const Check& c : cs.checks) failed += !passes(bad, c);
      CHECK_MESSAGE(failed > 0, std::string(cs.body) << ": the feature checks do not notice a map " << std::string(kMutation[kind]));
    }
  }
}
