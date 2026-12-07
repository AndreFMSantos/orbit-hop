// Oracles for the no-roll orbit camera: longitude/latitude about a polar axis (so the image never rolls), the blend from a body's pole to the
// ecliptic when zooming out, drag signs and pole stops, steady and Keplerian orbit speeds, the settle after a teleport, the hop's departure
// clearing, drag scaling, inertia and the input guard, and sub-pixel stability when the body is far from the origin (Neptune).
#include <algorithm>
#include <cmath>
#include <random>
#include <vector>
#include <doctest/doctest.h>

#include "ohop/bodies.hpp"
#include "ohop/camera.hpp"
#include "ohop/orbit_camera.hpp"

using namespace ohop;
using orbitcam::Frame;
using orbitcam::OrbitCamera;

namespace {

constexpr double kHalfPi = M_PI / 2;

struct NamedPole { const char* name; Vec3 pole; };

const std::vector<NamedPole>& poles() {
  static const std::vector<NamedPole> p = [] {
    const auto t = time::from_calendar(2026, 11, 23, 12, 0, 0);
    return std::vector<NamedPole>{{"ICRF z", {0, 0, 1}},
                                  {"uranus", orbitcam::body_pole(bodies::find("uranus"), t)},
                                  {"venus", orbitcam::body_pole(bodies::find("venus"), t)},
                                  {"ecliptic", bodies::ecliptic_to_icrf({0, 0, 1})}};
  }();
  return p;
}

constexpr double kLats[] = {-90, -89.999, -45, 0, 45, 90};

double angle(Vec3 a, Vec3 b) { return std::atan2(norm(cross(a, b)), dot(a, b)); }
double basis_angle(const cam::Basis& a, const cam::Basis& b) { return std::max({angle(a.fwd, b.fwd), angle(a.right, b.right), angle(a.up, b.up)}); }

void check_frame(const Frame& f, double tol) {
  CHECK(std::abs(norm(f.x) - 1) < tol);
  CHECK(std::abs(norm(f.y) - 1) < tol);
  CHECK(std::abs(norm(f.z) - 1) < tol);
  CHECK(std::abs(dot(f.x, f.y)) < tol);
  CHECK(std::abs(dot(f.y, f.z)) < tol);
  CHECK(std::abs(dot(f.x, f.z)) < tol);
  CHECK(norm(cross(f.x, f.y) - f.z) < tol);  // right-handed
}

}  // namespace

// ---- the legacy circle conversion (kept: --inc/--node/--phase and the old tests use it) ---------------------------------------------------

TEST_CASE("orbit offset: constant distance over a full orbit, any inclination and node") {
  for (const double inc : {0.0, 0.4, 1.2, M_PI / 2, 2.5}) {
    for (const double node : {0.0, 1.0, 4.0}) {
      for (int k = 0; k < 360; ++k) {
        const Vec3 p = orbitcam::orbit_offset(7.0e6, inc, node, k * M_PI / 180);
        CHECK(std::abs(norm(p) / 7.0e6 - 1) < 1e-14);
      }
    }
  }
}

TEST_CASE("orbit offset: inclination is the angle between the orbit normal and +z; the node is where the orbit crosses the equator going north") {
  const double inc = 0.7, node = 1.3;
  const Vec3 a = orbitcam::orbit_offset(1, inc, node, 0.0), b = orbitcam::orbit_offset(1, inc, node, 0.01);
  CHECK(std::abs(a.z) < 1e-15);
  CHECK(b.z > 0);                       // northbound at the ascending node
  CHECK(a.x == doctest::Approx(std::cos(node)));
  CHECK(a.y == doctest::Approx(std::sin(node)));
  const Vec3 n = normalize(cross(a, b));
  CHECK(std::acos(n.z) == doctest::Approx(inc).epsilon(1e-9));
}

// ---- frames ------------------------------------------------------------------------------------------------------------------------------

TEST_CASE("frame from a pole: orthonormal, right-handed, x is the ICRF x axis projected on the equator (the y axis when it is parallel)") {
  for (const auto& np : poles()) {
    const Frame f = orbitcam::frame_from_pole(np.pole);
    check_frame(f, 1e-14);
    CHECK(norm(f.z - normalize(np.pole)) < 1e-15);
    const Vec3 xp = Vec3{1, 0, 0} - dot(Vec3{1, 0, 0}, f.z) * f.z;
    CHECK(norm(f.x - normalize(xp)) < 1e-14);
  }
  const Frame fx = orbitcam::frame_from_pole({1, 0, 0});  // pole along ICRF x: x is parallel to the pole
  check_frame(fx, 1e-14);
  CHECK(norm(fx.x - Vec3{0, 1, 0}) < 1e-14);
  const Frame fz = orbitcam::frame_from_pole({0, 0, 1});
  CHECK(norm(fz.x - Vec3{1, 0, 0}) < 1e-15);
  CHECK(norm(fz.y - Vec3{0, 1, 0}) < 1e-15);
}

TEST_CASE("body pole: its own IAU pole (every catalogue body has one except the Sun, which uses ecliptic north)") {
  const auto t = time::from_calendar(2026, 11, 23, 12, 0, 0);
  const Vec3 ecl = bodies::ecliptic_to_icrf({0, 0, 1});
  CHECK(norm(orbitcam::body_pole(bodies::find("sun"), t) - ecl) < 1e-15);
  // Pluto and Charon: RA 132.993, Dec -6.163 (IAU 2009, unchanged in 2015), the same pole for both
  const double ra = 132.993 * M_PI / 180, dec = -6.163 * M_PI / 180;
  const Vec3 plu_pole{std::cos(dec) * std::cos(ra), std::cos(dec) * std::sin(ra), std::sin(dec)};
  CHECK(norm(orbitcam::body_pole(bodies::find("pluto"), t) - plu_pole) < 1e-9);
  CHECK(norm(orbitcam::body_pole(bodies::find("charon"), t) - plu_pole) < 1e-9);
  // the Galilean moons and Titan are within a fraction of a degree of their planet's pole; Triton is far from Neptune's (its orbit is inclined 157 deg)
  const Vec3 jup = orbitcam::body_pole(bodies::find("jupiter"), t);
  CHECK(angle(orbitcam::body_pole(bodies::find("io"), t), jup) * 180 / M_PI < 0.05);
  CHECK(angle(orbitcam::body_pole(bodies::find("titan"), t), orbitcam::body_pole(bodies::find("saturn"), t)) * 180 / M_PI < 0.5);
  CHECK(angle(orbitcam::body_pole(bodies::find("triton"), t), orbitcam::body_pole(bodies::find("neptune"), t)) * 180 / M_PI > 5);
  // Uranus lies on its side: its pole is ~82 deg from the ecliptic pole (the IAU axis tilt of 97.77 deg)
  const Vec3 ur = orbitcam::body_pole(bodies::find("uranus"), t);
  CHECK(std::abs(norm(ur) - 1) < 1e-14);
  CHECK(angle(ur, ecl) * 180 / M_PI == doctest::Approx(82.2).epsilon(2e-2));
}

// ---- camera basis: never rolls -----------------------------------------------------------------------------------------------------------

TEST_CASE("basis: orthonormal, right x up = -fwd, fwd looks at the focus, and right is perpendicular to the polar axis everywhere (poles included)") {
  for (const auto& np : poles()) {
    const Frame f = orbitcam::frame_from_pole(np.pole);
    for (const double latdeg : kLats) {
      for (int k = 0; k < 16; ++k) {
        OrbitCamera c;
        c.distance = 3e7;
        c.lon = -M_PI + 2 * M_PI * k / 16.0;
        c.lat = latdeg * M_PI / 180;
        const cam::Basis b = orbitcam::target_basis(c, f);
        INFO(np.name << " lat " << latdeg << " lon " << c.lon);
        CHECK(std::abs(norm(b.fwd) - 1) < 1e-14);
        CHECK(std::abs(norm(b.right) - 1) < 1e-14);
        CHECK(std::abs(norm(b.up) - 1) < 1e-14);
        CHECK(std::abs(dot(b.fwd, b.right)) < 1e-14);
        CHECK(std::abs(dot(b.fwd, b.up)) < 1e-14);
        CHECK(std::abs(dot(b.right, b.up)) < 1e-14);
        CHECK(norm(cross(b.right, b.up) + b.fwd) < 1e-14);
        CHECK(std::abs(dot(b.right, f.z)) < 1e-12);          // the no-roll claim
        CHECK(dot(b.up, f.z) >= -1e-14);                     // up points towards the pole it climbs to
        const orbitcam::Pose p = orbitcam::pose(c, f);
        CHECK(norm(p.basis.fwd + normalize(p.rel)) < 1e-14);  // the focus is on the optical axis
        CHECK(norm(p.rel) == doctest::Approx(3e7).epsilon(1e-14));
        CHECK(norm(orbitcam::direction(f, c.lon, c.lat) - normalize(p.rel)) < 1e-14);
      }
    }
  }
}

TEST_CASE("drag: right decreases the longitude, down increases the latitude, the latitude stops at exactly +-pi/2 and a drag back leaves at once") {
  OrbitCamera c;
  c.lon = 0.5; c.lat = 0.3;
  orbitcam::drag(c, 0.1, 0.0);  // the surface is dragged 0.1 rad to the right
  CHECK(c.lon == doctest::Approx(0.4).epsilon(1e-15));
  CHECK(c.lat == 0.3);
  orbitcam::drag(c, -0.25, 0.0);  // dragged left
  CHECK(c.lon == doctest::Approx(0.65).epsilon(1e-15));
  orbitcam::drag(c, 0.0, 0.1);  // down
  CHECK(c.lat == doctest::Approx(0.4).epsilon(1e-15));
  orbitcam::drag(c, 0.0, 10.0);
  CHECK(c.lat == kHalfPi);      // exactly the pole, no overshoot
  orbitcam::drag(c, 0.0, 0.5);
  CHECK(c.lat == kHalfPi);
  orbitcam::drag(c, 0.0, -0.01);  // back: leaves immediately, no accumulated overshoot
  CHECK(c.lat == doctest::Approx(kHalfPi - 0.01).epsilon(1e-15));
  orbitcam::drag(c, 0.0, -10.0);
  CHECK(c.lat == -kHalfPi);
  orbitcam::drag(c, 0.0, 0.02);
  CHECK(c.lat == doctest::Approx(-kHalfPi + 0.02).epsilon(1e-15));
  c.lon = M_PI - 0.01;  // longitude stays in (-pi, pi]
  orbitcam::drag(c, -0.05, 0.0);
  CHECK(std::abs(c.lon) <= M_PI);
  CHECK(std::abs(std::remainder(c.lon - (M_PI - 0.01 + 0.05), 2 * M_PI)) < 1e-12);
}

TEST_CASE("a random drag sequence never rolls the image, over every pole") {
  std::mt19937 rng(7);
  std::uniform_real_distribution<double> u(-0.6, 0.6);
  for (const auto& np : poles()) {
    const Frame f = orbitcam::frame_from_pole(np.pole);
    OrbitCamera c;
    c.distance = 1e7;
    double worst = 0;
    for (int i = 0; i < 5000; ++i) {
      orbitcam::drag(c, u(rng), u(rng));
      worst = std::max(worst, std::abs(dot(orbitcam::target_basis(c, f).right, f.z)));
    }
    INFO(np.name);
    CHECK(worst < 1e-12);
  }
}

TEST_CASE("position and basis are continuous across the poles in latitude and across the longitude wrap") {
  for (const auto& np : poles()) {
    const Frame f = orbitcam::frame_from_pole(np.pole);
    for (const double lon : {-3.0, -1.0, 0.0, 0.7, 2.5}) {
      OrbitCamera c;
      c.distance = 2e7; c.lon = lon;
      const int N = 20000;
      Vec3 prev_rel;
      cam::Basis prev;
      double worst_b = 0, worst_p = 0;
      for (int i = 0; i <= N; ++i) {
        c.lat = -kHalfPi + M_PI * i / N;
        const auto p = orbitcam::pose(c, f);
        if (i > 0) { worst_b = std::max(worst_b, basis_angle(p.basis, prev)); worst_p = std::max(worst_p, norm(p.rel - prev_rel) / c.distance); }
        prev = p.basis; prev_rel = p.rel;
      }
      INFO(np.name << " lon " << lon);
      CHECK(worst_b < 1.001 * M_PI / N);  // one step in latitude turns the view by exactly that step
      CHECK(worst_p < 1.001 * M_PI / N);
    }
    // at the pole itself the limit is reached from both sides
    for (const double lat : {-kHalfPi, kHalfPi}) {
      OrbitCamera a, b;
      a.distance = b.distance = 2e7; a.lon = b.lon = 1.1; a.lat = lat; b.lat = lat - (lat > 0 ? 1e-9 : -1e-9);
      CHECK(basis_angle(orbitcam::pose(a, f).basis, orbitcam::pose(b, f).basis) < 1e-8);
    }
    // across the longitude wrap
    OrbitCamera a, b;
    a.distance = b.distance = 2e7; a.lat = b.lat = 0.4; a.lon = M_PI - 1e-9; b.lon = -M_PI + 1e-9;
    CHECK(basis_angle(orbitcam::pose(a, f).basis, orbitcam::pose(b, f).basis) < 1e-8);
    CHECK(norm(orbitcam::pose(a, f).rel - orbitcam::pose(b, f).rel) / 2e7 < 1e-8);
  }
}

TEST_CASE("set direction: round trip, the pole keeps the longitude") {
  const Frame f = orbitcam::frame_from_pole(poles()[1].pole);
  for (const double lat : {-1.2, 0.0, 0.7}) {
    for (const double lon : {-3.0, -0.4, 2.2}) {
      const Vec3 d = orbitcam::direction(f, lon, lat);
      OrbitCamera e;
      orbitcam::set_direction(e, f, d);
      CHECK(std::abs(std::remainder(e.lon - lon, 2 * M_PI)) < 1e-12);
      CHECK(e.lat == doctest::Approx(lat).epsilon(1e-12));
    }
  }
  OrbitCamera p;
  p.lon = 0.9;
  orbitcam::set_direction(p, f, f.z);
  CHECK(p.lat == kHalfPi);
  CHECK(p.lon == 0.9);
}

TEST_CASE("legacy inc/node/phase conversion: set_direction reproduces the camera position of the old circle") {
  const Frame f = orbitcam::frame_from_pole(poles()[1].pole);
  for (const double inc : {0.0, 0.4, 1.2, M_PI / 2, 2.5}) {
    for (const double ph : {0.0, 1.0, 4.0}) {
      const Vec3 want = orbitcam::orbit_offset(1.0, inc, 0.8, ph);
      OrbitCamera c;
      c.distance = 5e6;
      orbitcam::set_direction(c, f, want);
      CHECK(norm(orbitcam::pose(c, f).rel - 5e6 * want) < 1e-6);
    }
  }
}

TEST_CASE("free look rotates the view away from the focus by exactly the commanded angles") {
  const Frame f = orbitcam::frame_from_pole(poles()[2].pole);
  OrbitCamera c;
  c.distance = 2.5e7; c.lat = 0.3; c.lon = 0.4;
  const auto p0 = orbitcam::pose(c, f);
  c.yaw = 0.2; c.pitch = 0.0;
  const auto p1 = orbitcam::pose(c, f);
  CHECK(std::acos(dot(p0.basis.fwd, p1.basis.fwd)) == doctest::Approx(0.2).epsilon(1e-12));
  c.yaw = 0.0; c.pitch = -0.35;
  const auto p2 = orbitcam::pose(c, f);
  CHECK(std::acos(dot(p0.basis.fwd, p2.basis.fwd)) == doctest::Approx(0.35).epsilon(1e-12));
  CHECK(norm(cross(p2.basis.right, p2.basis.up) + p2.basis.fwd) < 1e-14);
  CHECK(norm(p2.rel - p0.rel) < 1e-6);  // looking around does not move the camera
}

// ---- blending to the system view ---------------------------------------------------------------------------------------------------------

TEST_CASE("system weight: 0 up to 0.1 x the body-Sun distance, 1 from 1 x, monotonic in between (smoothstep in log distance)") {
  const double D = 1.5e11;
  CHECK(orbitcam::system_weight(1e3, D) == 0.0);
  CHECK(orbitcam::system_weight(0.1 * D, D) == 0.0);
  CHECK(orbitcam::system_weight(D, D) == 1.0);
  CHECK(orbitcam::system_weight(40 * D, D) == 1.0);
  CHECK(orbitcam::system_weight(std::sqrt(0.1) * D, D) == doctest::Approx(0.5).epsilon(1e-12));  // the log midpoint
  double prev = 0;
  for (int i = 0; i <= 4000; ++i) {
    const double w = orbitcam::system_weight(0.05 * D * std::pow(40.0, i / 4000.0), D);
    CHECK(w >= prev);
    CHECK(w >= 0.0);
    CHECK(w <= 1.0);
    prev = w;
  }
  CHECK(orbitcam::system_weight(1e9, 0.0) == 0.0);  // the Sun itself has no body-Sun distance
}

TEST_CASE("blended frame: orthonormal for every weight and every pair of poles; endpoints are exact") {
  for (const auto& a : poles()) {
    for (const auto& b : poles()) {
      const Frame fa = orbitcam::frame_from_pole(a.pole), fb = orbitcam::frame_from_pole(b.pole);
      for (int i = 0; i <= 100; ++i) {
        const Frame f = orbitcam::blend(fa, fb, i / 100.0);
        INFO(a.name << " -> " << b.name << " w " << i / 100.0);
        check_frame(f, 1e-12);
      }
      const Frame f0 = orbitcam::blend(fa, fb, 0.0), f1 = orbitcam::blend(fa, fb, 1.0);
      CHECK(norm(f0.z - fa.z) < 1e-14);
      CHECK(norm(f0.x - fa.x) < 1e-14);
      CHECK(norm(f1.z - fb.z) < 1e-14);
      CHECK(norm(f1.x - fb.x) < 1e-14);
    }
  }
}

TEST_CASE("zooming through the blend: the basis moves less than 0.05 rad per 1 % change of distance, poles included") {
  const double D = 1.5e11;
  for (const auto& a : poles()) {
    for (const auto& b : poles()) {
      const Frame fa = orbitcam::frame_from_pole(a.pole), fb = orbitcam::frame_from_pole(b.pole);
      for (const double lat : {-kHalfPi, -0.4, 0.0, 0.9, kHalfPi}) {
        OrbitCamera c;
        c.lon = 0.7; c.lat = lat;
        cam::Basis prev;
        double worst = 0;
        bool first = true;
        for (double d = 0.05 * D; d < 2 * D; d *= 1.01) {
          c.distance = d;
          const cam::Basis cur = orbitcam::target_basis(c, orbitcam::blend(fa, fb, orbitcam::system_weight(d, D)));
          if (!first) worst = std::max(worst, basis_angle(cur, prev));
          prev = cur; first = false;
        }
        INFO(a.name << " -> " << b.name << " lat " << lat);
        CHECK(worst < 0.05);
      }
    }
  }
}

// ---- orbit speeds ------------------------------------------------------------------------------------------------------------------------

TEST_CASE("steady orbit: one turn in 240 s at constant latitude, whatever the distance") {
  const double rate = 2 * M_PI / 240.0;
  for (const double dist : {1.001 * 6.4e6, 3e7, 1e12}) {
    OrbitCamera c;
    c.distance = dist; c.lon = 0.3; c.lat = 0.5;
    double gained = 0;
    for (int i = 0; i < 4800; ++i) {  // 240 s in 0.05 s frames
      const double before = c.lon;
      orbitcam::advance_orbit_steady(c, rate, 0.05);
      gained += std::remainder(c.lon - before, 2 * M_PI);
    }
    CHECK(gained == doctest::Approx(2 * M_PI).epsilon(1e-9));
    CHECK(std::abs(std::remainder(c.lon - 0.3, 2 * M_PI)) < 1e-9);
    CHECK(c.lat == 0.5);
    CHECK(c.distance == dist);
  }
  OrbitCamera still;
  still.lon = 1.0;
  orbitcam::advance_orbit_steady(still, 0.0, 10.0);  // stopped
  CHECK(still.lon == 1.0);
}

TEST_CASE("Keplerian orbit: period 2 pi sqrt(r^3/GM), distance constant, |latitude| never above the start, heading east at the start") {
  const auto& earth = bodies::catalogue()[size_t(bodies::find("earth"))];
  const double r = earth.radius + 400e3;
  const double T = 2 * M_PI * std::sqrt(r * r * r / earth.gm);
  CHECK(T / 60.0 == doctest::Approx(92.4).epsilon(5e-3));  // an ISS-like orbit is about 92.4 min
  CHECK(2 * M_PI / orbitcam::circular_rate(earth.gm, r) == doctest::Approx(T).epsilon(1e-12));
  const Frame f = orbitcam::frame_from_pole(poles()[1].pole);
  for (const double lat0 : {0.0, 0.5, -0.7, 80 * M_PI / 180, 1.2, -80 * M_PI / 180, kHalfPi, -kHalfPi}) {
    OrbitCamera c;
    c.distance = r; c.lon = 0.8; c.lat = lat0;
    const Vec3 start = orbitcam::direction(f, c.lon, c.lat);
    const int N = 2000;
    double max_abs_lat = 0, east_gain = 0;
    const bool interior = std::abs(lat0) > 0.1 && std::abs(lat0) < kHalfPi - 1e-6;
    for (int i = 0; i < N; ++i) {
      const double lon_before = c.lon;
      orbitcam::advance_orbit_kepler(c, f, earth.gm, T / N);
      if (i == 0) east_gain = std::remainder(c.lon - lon_before, 2 * M_PI);
      max_abs_lat = std::max(max_abs_lat, std::abs(c.lat));
      CHECK(c.distance == r);
      // |latitude| is at its maximum only at the start, at the antipode half a period later (latitude -lat0 there) and when the period is complete
      if (interior && i != N / 2 - 1 && i != N - 1) CHECK(std::abs(c.lat) < std::abs(lat0) - 1e-12);
      if (interior && i == N / 2 - 1) CHECK(c.lat == doctest::Approx(-lat0).epsilon(1e-9));
    }
    INFO("start latitude " << lat0);
    CHECK(max_abs_lat <= std::abs(lat0) + 1e-9);           // the first step is tangent to the parallel: the start is the highest point
    CHECK(norm(orbitcam::direction(f, c.lon, c.lat) - start) < 1e-8);  // back where it began after one period
    if (std::abs(lat0) < kHalfPi - 1e-6) CHECK(east_gain > 0);  // east at the start
    // half a period later it is on the far side of the great circle
    OrbitCamera h;
    h.distance = r; h.lon = 0.8; h.lat = lat0;
    for (int i = 0; i < N / 2; ++i) orbitcam::advance_orbit_kepler(h, f, earth.gm, T / N);
    CHECK(norm(orbitcam::direction(f, h.lon, h.lat) + start) < 1e-8);  // antipodal
  }
}

TEST_CASE("Keplerian orbit restarts from the new position after a drag") {
  const auto& earth = bodies::catalogue()[size_t(bodies::find("earth"))];
  const Frame f = orbitcam::frame_from_pole({0, 0, 1});
  OrbitCamera c;
  c.distance = 1e7; c.lat = 0.4;
  for (int i = 0; i < 100; ++i) orbitcam::advance_orbit_kepler(c, f, earth.gm, 30.0);
  orbitcam::drag(c, 0.0, -0.9);  // now at a different latitude: the new circle is east from here
  const double lat_after_drag = c.lat;
  double max_abs_lat = 0;
  for (int i = 0; i < 2000; ++i) { orbitcam::advance_orbit_kepler(c, f, earth.gm, 10.0); max_abs_lat = std::max(max_abs_lat, std::abs(c.lat)); }
  CHECK(max_abs_lat <= std::abs(lat_after_drag) + 1e-9);
}

// ---- teleport and settle -----------------------------------------------------------------------------------------------------------------

TEST_CASE("teleport: the displayed view starts where the old one was and settles exactly onto the new target") {
  const Frame f_old = orbitcam::frame_from_pole(poles()[2].pole), f_new = orbitcam::frame_from_pole(poles()[1].pole);
  OrbitCamera c;
  c.distance = 2.5e7; c.lat = 0.3; c.lon = 0.4;
  const double R_old = 6.4e6, R_new = 7.0e7;
  const auto before = orbitcam::pose(c, f_old);
  c.lon = -2.0; c.lat = -0.2;  // the new target direction (face the Sun, say)
  orbitcam::teleport(c, before, R_old, /*new distance*/ 2.1e8, R_new, f_new);
  const auto start = orbitcam::pose(c, f_new);
  CHECK(std::acos(std::min(1.0, dot(start.basis.fwd, before.basis.fwd))) < 1e-9);          // same view direction, no pop
  CHECK(basis_angle(start.basis, before.basis) < 1e-9);                                     // same roll too
  CHECK(norm(start.rel) / R_new == doctest::Approx(norm(before.rel) / R_old).epsilon(1e-9));  // same apparent size
  for (int i = 0; i < 600; ++i) orbitcam::settle(c, 1.0 / 60.0);
  const auto end = orbitcam::pose(c, f_new);
  CHECK(norm(end.rel) == doctest::Approx(2.1e8).epsilon(1e-6));
  OrbitCamera ref = c; ref.q_off = {}; ref.log_off = 0;
  CHECK(basis_angle(end.basis, orbitcam::pose(ref, f_new).basis) < 1e-9);
  CHECK(c.q_off.w == 1.0);  // dropped once far below a pixel
  CHECK(c.log_off == 0.0);
}

TEST_CASE("Neptune, minimum field of view: camera-relative geometry is stable to far below a pixel") {
  // Worst case for float/double trouble: the body is 4.5e12 m from the origin, the camera 1000 km up, FOV 0.1 degree at 1080 px.
  const int nep = bodies::find("neptune");
  const auto& nb = bodies::catalogue()[size_t(nep)];
  const double r = nb.radius + 1.0e6, fov = 0.1 * M_PI / 180;
  const double pixel_m = 2 * std::tan(0.5 * fov) / 1080.0 * (r - nb.radius);  // metres per pixel at the surface below the camera
  const Frame f = orbitcam::frame_from_pole(orbitcam::body_pole(nep, time::from_calendar(2026, 11, 23, 0, 0, 0)));
  OrbitCamera c; c.distance = r; c.lat = 0.5;
  auto t = time::from_calendar(2026, 11, 23, 0, 0, 0);
  double worst = 0;
  Vec3 prev = {0, 0, 0};
  double worst_step_dev = 0;
  for (int i = 0; i < 600; ++i) {
    t = time::advance(t, 1.0 / 60.0);
    orbitcam::advance_orbit_kepler(c, f, nb.gm, 1.0 / 60.0);
    orbitcam::settle(c, 1.0 / 60.0);
    const auto p = orbitcam::pose(c, f);
    const Vec3 body = bodies::position(nep, t);
    const Vec3 world = body + p.rel;              // what a naive engine would store
    const Vec3 rel2 = world - body;                // and then recover
    worst = std::max(worst, norm(rel2 - p.rel));
    if (i > 0) worst_step_dev = std::max(worst_step_dev, std::abs(norm(p.rel - prev) - r * orbitcam::circular_rate(nb.gm, r) / 60.0));
    prev = p.rel;
  }
  CHECK(worst / pixel_m < 0.01);              // even the naive route is < 1% of a pixel; the project route (stay relative) has no such error at all
  CHECK(worst_step_dev / pixel_m < 0.01);     // per-frame displacement is exactly the circular speed times dt
}

// ---- the hop's departure -----------------------------------------------------------------------------------------------------------------

TEST_CASE("departure: the smallest great-circle rotation that makes the outgoing ray clear the origin sphere") {
  std::mt19937 rng(3);
  std::uniform_real_distribution<double> u(-1, 1);
  auto unit = [&] { Vec3 v; do { v = {u(rng), u(rng), u(rng)}; } while (norm(v) < 0.2); return normalize(v); };
  const double R = 6.4e6, rho = 1.05 * R;
  int rotated = 0;
  for (int i = 0; i < 4000; ++i) {
    const Vec3 d = unit(), dir = unit();
    const double r = R * (i % 5 == 0 ? 1.001 : i % 5 == 1 ? 1.04 : 1.5 + 3.0 * (i % 7));
    const Vec3 out = orbitcam::rotate_to_clear(d, r, rho, dir);
    CHECK(std::abs(norm(out) - 1) < 1e-14);
    CHECK(!cam::ray_sphere(r * out, dir, rho).hit);
    const double turned = angle(d, out);
    if (turned > 1e-9) {
      ++rotated;
      // minimal: a little less rotation along the same great circle would still hit
      const Vec3 axis = normalize(cross(d, dir));
      const Vec3 short_of = quat::rotate(quat::from_axis_angle(axis, turned - 1e-4), d);
      if (turned > 2e-4 && r > rho) CHECK(cam::ray_sphere(r * short_of, dir, rho).hit);
      CHECK(angle(out, dir) < angle(d, dir));  // towards the direction of travel, in the plane of d and dir
    } else {
      CHECK(!cam::ray_sphere(r * d, dir, rho).hit);  // already clear: untouched
    }
  }
  CHECK(rotated > 100);
  // straight through the body: the camera is on the far side of the origin
  const Vec3 d{0, 0, 1};
  const Vec3 out = orbitcam::rotate_to_clear(d, 3 * R, rho, {0, 0, -1});
  CHECK(!cam::ray_sphere(3 * R * out, {0, 0, -1}, rho).hit);
  CHECK(angle(d, out) < M_PI / 2 + 1e-9);
}

// ---- mouse: scale, inertia, input guard --------------------------------------------------------------------------------------------------

TEST_CASE("drag scale: the surface point at the disc centre follows the cursor near the planet, capped far away, a fixed angle per pixel in the system view") {
  const double fov = 40 * M_PI / 180;
  const int h = 720, wpx = 1280;
  const double cap = M_PI / wpx;  // the full window width is 180 degrees
  // 3 radii away: one pixel at the centre covers (3-1) R * 2 tan(fov/2) / h of surface, i.e. that over R radians
  const double near = orbitcam::drag_scale(3.0, fov, h, wpx, 0.0);
  CHECK(near == doctest::Approx(2.0 * 2 * std::tan(0.5 * fov) / h).epsilon(1e-12));
  CHECK(near < cap);
  CHECK(orbitcam::drag_scale(1000.0, fov, h, wpx, 0.0) == doctest::Approx(cap).epsilon(1e-12));  // capped far away
  CHECK(orbitcam::drag_scale(1.001, fov, h, wpx, 0.0) > 0);
  CHECK(orbitcam::drag_scale(3.0, fov, h, wpx, 1.0) == doctest::Approx(cap).epsilon(1e-12));      // system view: fixed
  CHECK(orbitcam::drag_scale(1000.0, fov, h, wpx, 1.0) == doctest::Approx(cap).epsilon(1e-12));
  double prev = orbitcam::drag_scale(3.0, fov, h, wpx, 0.0);
  for (int i = 1; i <= 100; ++i) {  // continuous in the weight
    const double s = orbitcam::drag_scale(3.0, fov, h, wpx, i / 100.0);
    CHECK(std::abs(s - prev) < 0.02 * cap + 1e-12);
    prev = s;
  }
}

TEST_CASE("longitude gain: the planet turns about its axis faster near the poles so the point under the cursor follows, bounded") {
  CHECK(orbitcam::lon_gain(0.0, 0.0) == doctest::Approx(1.0).epsilon(1e-12));
  CHECK(orbitcam::lon_gain(1.0, 0.0) == doctest::Approx(1.0 / std::cos(1.0)).epsilon(1e-12));
  CHECK(orbitcam::lon_gain(kHalfPi, 0.0) <= 1.0 / 0.3 + 1e-12);  // bounded at the pole
  CHECK(orbitcam::lon_gain(-kHalfPi, 0.0) == orbitcam::lon_gain(kHalfPi, 0.0));
  CHECK(orbitcam::lon_gain(1.4, 1.0) == 1.0);                     // system view: plain
}

TEST_CASE("inertia: decays with a 0.3 s time constant, carries v x 0.3 s further, and is none if the cursor was still for 100 ms") {
  orbitcam::Glide g;
  for (int i = 0; i < 60; ++i) g.sample(0.01, -0.004, 0.01);  // steady 1 rad/s in lon, -0.4 rad/s in lat
  CHECK(g.vlon == doctest::Approx(1.0).epsilon(1e-6));
  CHECK(g.vlat == doctest::Approx(-0.4).epsilon(1e-6));
  orbitcam::Glide moving = g, still = g;
  moving.release();
  OrbitCamera a, b;
  const double lon0 = a.lon;
  for (int i = 0; i < 1000; ++i) moving.step(a, 0.01);
  CHECK(a.lon - lon0 == doctest::Approx(0.3).epsilon(1e-2));  // integral of v exp(-t/0.3)
  CHECK(a.lat == doctest::Approx(-0.12).epsilon(1e-2));
  // after one time constant the speed is 1/e
  orbitcam::Glide t = g;
  t.release();
  OrbitCamera tmp;
  for (int i = 0; i < 300; ++i) t.step(tmp, 0.001);
  CHECK(t.vlon == doctest::Approx(std::exp(-1.0)).epsilon(1e-3));
  // still for 100 ms before release: no glide
  still.wait(0.05);
  still.wait(0.06);
  still.release();
  for (int i = 0; i < 100; ++i) still.step(b, 0.01);
  CHECK(b.lon == 0.0);
  CHECK(b.lat == 0.0);
  // a pole stops the glide
  orbitcam::Glide up;
  for (int i = 0; i < 30; ++i) up.sample(0.0, 0.05, 0.01);
  up.release();
  OrbitCamera c;
  c.lat = 1.5;
  for (int i = 0; i < 100; ++i) up.step(c, 0.01);
  CHECK(c.lat == kHalfPi);
  CHECK(up.vlat == 0.0);
}

TEST_CASE("input guard: motion across a focus loss or a frame over 250 ms is discarded") {
  orbitcam::MotionGuard g;
  CHECK(g.accept(true, 0.016));
  CHECK(g.accept(true, 0.25));       // at the limit still fine
  CHECK(!g.accept(true, 0.251));     // a hitch: the cursor moved while nothing was drawn
  CHECK(g.accept(true, 0.016));      // the next normal frame is trusted again
  CHECK(!g.accept(false, 0.016));    // not focused
  CHECK(!g.accept(false, 0.016));
  CHECK(!g.accept(true, 0.016));     // the first frame after regaining focus: the cursor may have jumped
  CHECK(g.accept(true, 0.016));
}

// ---- resolved focus offset, hop up ---------------------------------------------------------------------------------------------------------

TEST_CASE("hop up: the departure up carried about the swing axis is orthogonal to the look, continuous, deterministic, and never flips when the look sweeps through it") {
  const Vec3 look0 = normalize(Vec3{0.3, -0.8, 0.5});
  const Vec3 up0 = normalize(cross(cross(look0, Vec3{0, 0, 1}), look0));
  const Vec3 dest = normalize(Vec3{-0.2, 0.9, 0.4});
  for (const bool through_up : {false, true}) {
    // look sweeps from look0 to a final direction; in the second case the swing plane contains up0, so the look passes straight through it
    const Vec3 axis = through_up ? orbitcam::swing_axis(look0, up0, up0) : orbitcam::swing_axis(look0, dest, up0);
    Vec3 prev_up{};
    double worst_jump = 0, worst_orth = 0;
    const int N = 4000;
    for (int i = 0; i <= N; ++i) {
      const double th = M_PI * i / N;                                   // the look turns by th about the axis
      const Vec3 look = quat::rotate(quat::from_axis_angle(axis, th), look0);
      const Vec3 up = orbitcam::hop_up(look0, up0, axis, look);
      CHECK(std::abs(norm(up) - 1) < 1e-12);
      worst_orth = std::max(worst_orth, std::abs(dot(up, look)));
      if (i > 0) worst_jump = std::max(worst_jump, angle(up, prev_up));
      prev_up = up;
      // for a pure rotation about the axis the carried up is exactly the rotated up: no roll
      const Vec3 want = quat::rotate(quat::from_axis_angle(axis, th), up0);
      CHECK(norm(up - want) < 1e-9);
    }
    CHECK(worst_orth < 1e-12);
    CHECK(worst_jump < 2 * M_PI / N);
    // and when the look swings the other way (negative angle, through -e2), the up follows it
    for (int i = 1; i <= 200; ++i) {
      const double th = -M_PI * i / 201;
      const Vec3 look = quat::rotate(quat::from_axis_angle(axis, th), look0);
      CHECK(norm(orbitcam::hop_up(look0, up0, axis, look) - quat::rotate(quat::from_axis_angle(axis, th), up0)) < 1e-9);
    }  // a step of the look moves the up by about the same angle at most
  }
  // the degenerate swing (destination straight behind): a defined axis, orthogonal to the look
  const Vec3 ax = orbitcam::swing_axis(look0, -1.0 * look0, up0);
  CHECK(std::abs(norm(ax) - 1) < 1e-14);
  CHECK(std::abs(dot(ax, look0)) < 1e-14);
}
