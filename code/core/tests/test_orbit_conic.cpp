// Oracles for the smoothed planet conic: the line of an outer planet does not wobble from frame to frame (Pluto's centre circles the Pluto-Charon
// barycentre every 6.39 d, and heliocentric elements carry the Sun's reflex motion), yet it still passes exactly through the body.
#include <algorithm>
#include <cmath>
#include <doctest/doctest.h>
#include <vector>

#include "ohop/bodies.hpp"
#include "ohop/ephemeris.hpp"
#include "ohop/orbit_conic.hpp"
#include "ohop/orbit_line.hpp"

using namespace ohop;

namespace {
struct Ephem {
  eph::Ephemeris e;
  Ephem() {
    std::string err;
    REQUIRE_MESSAGE(e.load(OHOP_EPH_FILE, &err), err);
    bodies::set_ephemeris(&e);
  }
  ~Ephem() { bodies::set_ephemeris(nullptr); }
};

constexpr double kPxPerAu = 22.5;  // the system view at 1440p: Neptune's orbit fits the free height
using Line = std::vector<Vec3>;     // points of the line in the Sun-centred frame, ICRF axes, metres

// the ellipse as drawn now: the old way (osculating about the Sun) or the smoothed conic, relative to the Sun
Line naive_line(int idx, const time::Epoch& t, int n = 360) {
  const auto& cat = bodies::catalogue();
  const kepler::State a = bodies::state(idx, t), c = bodies::state(0, t);
  const kepler::OrbitShape sh = kepler::orbit_shape(a.r - c.r, a.v - c.v, cat[0].gm + cat[size_t(idx)].gm);
  Line l;
  if (sh.valid) for (int k = 0; k < n; ++k) l.push_back(sh.point(2 * M_PI * k / n));
  return l;
}
orbit_conic::Conic smooth_conic(int idx, const time::Epoch& t) {
  return orbit_conic::for_planet(idx, [&](int j) { return bodies::state(j, t); }, [&](int j) { return bodies::catalogue()[size_t(j)].gm; });
}
Line smooth_line(int idx, const time::Epoch& t, int n = 360) {
  const orbit_conic::Conic c = smooth_conic(idx, t);
  const Vec3 sun = bodies::state(0, t).r;
  Line l;
  if (c.valid) for (int k = 0; k < n; ++k) l.push_back(c.focus - sun + c.shift + c.shape.point(2 * M_PI * k / n));
  return l;
}
// largest distance from a point of `a` to the polyline `ref`
double hausdorff(const Line& a, const Line& ref) {
  double worst = 0;
  for (const Vec3& p : a) {
    double best = 1e300;
    for (size_t k = 0; k < ref.size(); ++k) {
      const Vec3 A = ref[k], B = ref[(k + 1) % ref.size()], d = B - A;
      const double t = std::clamp(dot(p - A, d) / dot(d, d), 0.0, 1.0);
      best = std::min(best, norm(p - (A + t * d)));
    }
    worst = std::max(worst, best);
  }
  return worst;
}
}  // namespace

TEST_CASE("planet lines do not wobble from frame to frame (0.5 d steps over 2 years), the old heliocentric ones do") {
  Ephem E;
  const time::Epoch t0 = time::from_calendar(2024, 3, 1, 0, 0, 0);
  double worst_new = 0, worst_old = 0;
  int worst_old_body = 0;
  for (const char* nm : {"mercury", "venus", "earth", "mars", "jupiter", "saturn", "uranus", "neptune", "pluto"}) {
    const int idx = bodies::find(nm);
    double w_new = 0, w_old = 0;
    for (int k = 0; k < 60; ++k) {
      const time::Epoch a = time::advance(t0, 6.1 * 86400.0 * k), b = time::advance(a, 0.5 * 86400.0);
      w_new = std::max(w_new, hausdorff(smooth_line(idx, b), smooth_line(idx, a, 4320)));
      w_old = std::max(w_old, hausdorff(naive_line(idx, b), naive_line(idx, a, 4320)));
    }
    worst_new = std::max(worst_new, w_new * kPxPerAu / bodies::kAu);
    if (w_old > worst_old) { worst_old = w_old; worst_old_body = idx; }
    CHECK_MESSAGE(w_new * kPxPerAu / bodies::kAu < 0.1, std::string(nm) << ": " << w_new * kPxPerAu / bodies::kAu << " px per half day");
  }
  MESSAGE("worst frame-to-frame step: smoothed " << worst_new << " px, old " << worst_old * kPxPerAu / bodies::kAu << " px (" << bodies::catalogue()[size_t(worst_old_body)].name << ")");
  // The old line of Pluto jumps by 9.6 px between two frames half a day apart (Charon), Neptune by 0.22 px (Triton), so the 0.1 px bound above has teeth.
  // Uranus keeps 0.04 px: its small moons are not in the catalogue, so its own wobble about the system barycentre cannot be removed.
  CHECK(worst_old * kPxPerAu / bodies::kAu > 5.0);
}

TEST_CASE("the smoothed line passes exactly through the body, its anchor lies on the ellipse") {
  Ephem E;
  for (const char* nm : {"earth", "jupiter", "saturn", "neptune", "pluto"}) {
    const int idx = bodies::find(nm);
    for (int k = 0; k < 40; ++k) {
      const time::Epoch t = time::advance(time::from_calendar(2022, 1, 1, 0, 0, 0), 173.0 * 86400 * k);
      const orbit_conic::Conic c = smooth_conic(idx, t);
      REQUIRE(c.valid);
      const double E1 = orbit_line::anchor_anomaly(c.shape, c.anchor);
      CHECK(norm(c.shape.point(E1) - c.anchor) < 1.0);                                          // 1 m of 4e12
      const Vec3 body_rel = bodies::state(idx, t).r - c.focus;                                   // the body relative to the focus
      CHECK(norm((c.shift + c.shape.point(E1)) - body_rel) < 1.0);                              // the drawn line has a vertex on the body
    }
  }
}

TEST_CASE("the offset of Pluto from its system barycentre is the Charon wobble (2035 km)") {
  Ephem E;
  const int pluto = bodies::find("pluto");
  const time::Epoch t = time::from_calendar(2030, 5, 5, 0, 0, 0);
  const orbit_conic::Conic c = smooth_conic(pluto, t);
  CHECK(norm(c.shift) / 1e3 == doctest::Approx(2035.0).epsilon(0.05));
}
