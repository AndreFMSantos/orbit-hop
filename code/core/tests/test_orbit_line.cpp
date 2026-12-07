// Oracles for the adaptive orbit polyline: it passes through the body (anchor vertex, <= 1 px), follows the true conic (chord error against a
// dense reference), keeps a line that runs past the camera drawn up to the frame edge, stays in front of the camera and within the point budget.
#include <algorithm>
#include <cmath>
#include <doctest/doctest.h>
#include <random>
#include <vector>

#include "ohop/bodies.hpp"
#include "ohop/ephemeris.hpp"
#include "ohop/orbit_line.hpp"

using namespace ohop;

namespace {
constexpr int kW = 1280, kH = 720;
constexpr double kFov = 50.0 * M_PI / 180;

struct Ephem {  // binds the baked ephemeris for one test case (moons only exist there), unbinds on exit
  eph::Ephemeris e;
  Ephem() {
    std::string err;
    REQUIRE_MESSAGE(e.load(OHOP_EPH_FILE, &err), err);
    bodies::set_ephemeris(&e);
  }
  ~Ephem() { bodies::set_ephemeris(nullptr); }
};

bool screen(const cam::Basis& b, Vec3 d, double& x, double& y) { return cam::project(b, d, kFov, kW, kH, x, y); }
bool inside(double x, double y) { return x >= 0 && y >= 0 && x <= kW && y <= kH; }

// distance in px from (x, y) to the polyline drawn by `pts` (segments between consecutive points not marked start)
double dist_to_drawn(const std::vector<orbit_line::LinePoint>& pts, const cam::Basis& b, double x, double y) {
  double best = 1e30;
  auto seg = [&](double ax, double ay, double bx, double by) {
    const double dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy;
    const double t = l2 > 0 ? std::clamp(((x - ax) * dx + (y - ay) * dy) / l2, 0.0, 1.0) : 0.0;
    best = std::min(best, std::hypot(x - (ax + t * dx), y - (ay + t * dy)));
  };
  for (size_t i = 0; i < pts.size(); ++i) {
    double ax, ay;
    if (!screen(b, pts[i].p, ax, ay)) continue;
    if (i + 1 == pts.size() || pts[i + 1].start) { seg(ax, ay, ax, ay); continue; }
    double bx, by;
    if (screen(b, pts[i + 1].p, bx, by)) seg(ax, ay, bx, by);
  }
  return best;
}

struct Case { int body; time::Epoch t; double dist_r; Vec3 dir; };
}  // namespace

TEST_CASE("orbit line: passes through the body and follows the conic, for every body, date, distance and direction") {
  Ephem eph;
  const auto& cat = bodies::catalogue();
  const time::Epoch dates[] = {time::from_calendar(2021, 3, 5, 12, 0, 0), time::from_calendar(2026, 11, 24, 12, 0, 0), time::from_calendar(2038, 7, 1, 12, 0, 0)};
  const Vec3 dirs[] = {normalize(Vec3{1, 0.2, 0.3}), normalize(Vec3{-0.4, 1, -0.7}), normalize(Vec3{0.1, -0.2, 1}), normalize(Vec3{-1, -1, -0.1})};
  double worst_body = 0, worst_chord = 0;
  size_t most_points = 0;
  for (int i = 1; i < int(cat.size()); ++i) {
    for (const auto& t : dates) {
      const int par = cat[size_t(i)].parent;
      const kepler::State me = bodies::state(i, t), pa = bodies::state(par, t);
      const kepler::OrbitShape sh = kepler::orbit_shape(me.r - pa.r, me.v - pa.v, cat[size_t(par)].gm + cat[size_t(i)].gm);
      REQUIRE_MESSAGE(sh.valid, cat[size_t(i)].name);
      const Vec3 centre = pa.r - me.r;  // frame: body i at the origin
      const double E0 = orbit_line::anchor_anomaly(sh, -1.0 * centre);
      for (const double dr : {3.0, 30.0, 1000.0}) {
        for (const Vec3& dir : dirs) {
          const Vec3 cam_rel = (dr * cat[size_t(i)].radius) * dir;
          const cam::Basis b = cam::look_at(cam_rel, {0, 0, 0});
          const auto line = orbit_line::build(sh, centre, E0, cam_rel, b, kFov, kW, kH);
          INFO(cat[size_t(i)].name << " dist " << dr << " R");
          REQUIRE(!line.empty());
          most_points = std::max(most_points, line.size());
          // the body (image centre) is on the drawn line
          worst_body = std::max(worst_body, dist_to_drawn(line, b, 0.5 * kW, 0.5 * kH));
          // chord error: dense reference vertices inside the window against the drawn polyline
          std::vector<double> es;
          for (int k = 0; k < 20000; ++k) es.push_back(E0 + 2 * M_PI * k / 20000);
          for (int k = 0; k < 4000; ++k) { const double d = std::pow(10.0, -9 + 9.0 * k / 4000); es.push_back(E0 + d); es.push_back(E0 - d); }
          for (const double E : es) {
            double x, y;
            if (!screen(b, centre + sh.point(E) - cam_rel, x, y) || !inside(x, y)) continue;
            worst_chord = std::max(worst_chord, dist_to_drawn(line, b, x, y));
          }
        }
      }
    }
  }
  MESSAGE("worst body offset " << worst_body << " px, worst chord error " << worst_chord << " px, most points " << most_points);
  CHECK(worst_body < 1.0);
  CHECK(worst_chord < 1.0);
  CHECK(most_points <= 4096);
}

TEST_CASE("orbit line: every point is in front of the camera, whatever the camera does") {
  Ephem eph;
  const auto& cat = bodies::catalogue();
  const time::Epoch t = time::from_calendar(2026, 11, 24, 12, 0, 0);
  const int i = bodies::find("earth");
  const kepler::State me = bodies::state(i, t), pa = bodies::state(0, t);
  const kepler::OrbitShape sh = kepler::orbit_shape(me.r - pa.r, me.v - pa.v, cat[0].gm + cat[size_t(i)].gm);
  const Vec3 centre = pa.r - me.r;
  const double E0 = orbit_line::anchor_anomaly(sh, -1.0 * centre);
  // cameras all around, looking at the body, away from it, and sideways; some beside the orbit, some far outside it
  for (const double dist : {1e7, 3e9, 1.5e11, 5e11}) {
    for (int k = 0; k < 24; ++k) {
      const Vec3 dir = normalize(Vec3{std::cos(k * 0.7), std::sin(k * 0.7) * 0.8, std::sin(k * 1.3)});
      const Vec3 cam_rel = dist * dir;
      for (const Vec3 look : {Vec3{0, 0, 0}, 2.0 * cam_rel, cam_rel + Vec3{0, 1e9, 3e8}}) {
        const cam::Basis b = cam::look_at(cam_rel, look);
        const auto line = orbit_line::build(sh, centre, E0, cam_rel, b, kFov, kW, kH);
        CHECK(line.size() <= 4096);
        for (const auto& p : line) { CHECK(dot(p.p, b.fwd) > 0); }
      }
    }
  }
}

TEST_CASE("orbit line: a line running past the camera stays drawn up to the frame edge") {
  Ephem eph;
  const auto& cat = bodies::catalogue();
  const time::Epoch t = time::from_calendar(2026, 11, 24, 12, 0, 0);
  const int i = bodies::find("earth");
  const kepler::State me = bodies::state(i, t), pa = bodies::state(0, t);
  const kepler::OrbitShape sh = kepler::orbit_shape(me.r - pa.r, me.v - pa.v, cat[0].gm + cat[size_t(i)].gm);
  const Vec3 centre = pa.r - me.r;
  const double E0 = orbit_line::anchor_anomaly(sh, -1.0 * centre);
  const Vec3 n = normalize(cross(sh.P, sh.Q));
  for (const double above : {1e6, 1e7, 1e9}) {
    const Vec3 cam_rel = above * n;  // the orbit plane passes at distance `above` below the camera, which looks straight down onto it
    cam::Basis b;
    b.fwd = -1.0 * n; b.right = sh.P; b.up = cross(b.right, b.fwd);
    const auto line = orbit_line::build(sh, centre, E0, cam_rel, b, kFov, kW, kH);
    REQUIRE(!line.empty());
    double reach = 0;
    int starts = 0;
    for (const auto& p : line) {
      double x = 0, y = 0;
      REQUIRE(screen(b, p.p, x, y));
      reach = std::max(reach, std::max(std::abs(x - 0.5 * kW) / (0.5 * kW), std::abs(y - 0.5 * kH) / (0.5 * kH)));
      starts += p.start;
    }
    CHECK(starts >= 1);
    CHECK(reach >= 1.0);
    // and the part that is on screen is a continuous curve: reference vertices in the window lie on the drawn line
    double worst = 0;
    for (int k = 0; k < 20000; ++k) {
      double x = 0, y = 0;
      if (screen(b, centre + sh.point(E0 + 2 * M_PI * k / 20000) - cam_rel, x, y) && inside(x, y)) worst = std::max(worst, dist_to_drawn(line, b, x, y));
    }
    CHECK(worst < 1.0);
  }
}

TEST_CASE("orbit line: an edge-on ring around the focus body loses exactly the arc behind it, to the limb") {
  const double R = 1.0e6;
  for (const double tilt : {0.0, 0.02}) {
    for (const double rho_r : {1.5, 3.0}) {
      for (const double D_r : {8.0, 30.0, 300.0}) {
        kepler::OrbitShape sh;
        sh.valid = true; sh.a = rho_r * R; sh.e = 0; sh.P = {1, 0, 0}; sh.Q = {0, 1, 0};
        const Vec3 cam_rel = (D_r * R) * Vec3{std::cos(tilt), 0, std::sin(tilt)};
        const cam::Basis b = cam::look_at(cam_rel, {0, 0, 0});
        const auto line = orbit_line::cut_behind_sphere(orbit_line::build(sh, {0, 0, 0}, M_PI / 2, cam_rel, b, kFov, kW, kH), cam_rel, R);
        INFO("tilt " << tilt << " ring " << rho_r << " R, camera " << D_r << " R");
        REQUIRE(!line.empty());
        auto hidden = [&](Vec3 p, double r) {  // p camera-relative
          const double dn = norm(p);
          const cam::Hit h = cam::ray_sphere(cam_rel, (1.0 / dn) * p, r);
          return h.hit && h.t < dn;
        };
        for (const auto& q : line) CHECK(!hidden(q.p, 0.9999 * R));  // nothing behind the body survives
        // the front arc is all there: every visible reference point in the window lies on the drawn line
        double worst = 0;
        for (int k = 0; k < 20000; ++k) {
          const Vec3 p = sh.point(2 * M_PI * k / 20000) - cam_rel;
          double x = 0, y = 0;
          if (hidden(p, 1.0001 * R) || !screen(b, p, x, y) || !inside(x, y)) continue;
          worst = std::max(worst, dist_to_drawn(line, b, x, y));
        }
        CHECK(worst < 1.0);
        // the cuts end on the limb: a free end near the silhouette is within 1 px of its circle (the body is at the image centre)
        const double r_px = cam::sphere_pixel_radius(R, D_r * R, kFov, kH);
        int cuts = 0;
        for (size_t k = 0; k < line.size(); ++k) {
          const bool end = k == 0 || line[k].start || k + 1 == line.size() || line[k + 1].start;
          double x = 0, y = 0;
          if (!end || !screen(b, line[k].p, x, y)) continue;
          const double r = std::hypot(x - 0.5 * kW, y - 0.5 * kH);
          if (r < 1.25 * r_px) { CHECK(std::abs(r - r_px) < 1.0); ++cuts; }
        }
        CHECK(cuts >= 2);
      }
    }
  }
}

TEST_CASE("cut behind a sphere: random segments agree with the ray test sample by sample; camera at the centre leaves the line alone") {
  std::mt19937 g(7);
  std::uniform_real_distribution<double> u(-1, 1);
  const double R = 1;
  int samples = 0, bad = 0;
  for (int n = 0; n < 20000; ++n) {
    const Vec3 cam{30 * u(g), 30 * u(g), 30 * u(g)};
    if (norm(cam) <= R) continue;
    const Vec3 a = 60.0 * Vec3{u(g), u(g), u(g)} - cam, b = 60.0 * Vec3{u(g), u(g), u(g)} - cam;
    const auto out = orbit_line::cut_behind_sphere({{a, true}, {b, false}}, cam, R);
    for (int k = 0; k <= 100; ++k) {
      const Vec3 p = a + (k / 100.0) * (b - a);
      const double dn = norm(p);
      const cam::Hit hit = cam::ray_sphere(cam, (1.0 / dn) * p, R);
      const bool hid = hit.hit && hit.t < dn;
      if (std::abs(norm(cross(normalize(p), normalize(-1.0 * cam))) - R / norm(cam)) < 1e-2) continue;  // on the limb either answer is right
      bool drawn = false;
      for (size_t i = 1; i < out.size(); ++i) {
        if (out[i].start) continue;
        const Vec3 d = out[i].p - out[i - 1].p;
        const double l2 = dot(d, d), t = l2 > 0 ? dot(p - out[i - 1].p, d) / l2 : 0;
        if (t >= -1e-6 && t <= 1 + 1e-6 && norm(p - out[i - 1].p - t * d) < 1e-6 * dn) drawn = true;
      }
      ++samples;
      bad += hid == drawn;
    }
  }
  MESSAGE(bad << " of " << samples << " samples disagree");
  CHECK(bad <= samples / 5000);  // only a hidden stretch shorter than a sample step can be missed
  const std::vector<orbit_line::LinePoint> line = {{{1, 2, 3}, true}, {{4, 5, 6}, false}};
  const auto same = orbit_line::cut_behind_sphere(line, {0, 0, 0}, 1.0);
  REQUIRE(same.size() == 2);
  CHECK(same[1].p.x == 4);
}

TEST_CASE("orbit line: an eccentric orbit brushing the focus body's limb is cut on the true limb, not on a chord") {
  // Callisto about Jupiter x5 (a what-if: the speed is unchanged, the GM is five times larger, so the osculating orbit is a = 15 R, e = 0.80),
  // seen from 12 R of Jupiter at the frame of the selftest where the orbit's image just clears the limb. A hidden-test on the chord cuts a 6 px
  // stretch that is visible on the true curve (2.5 px from the sample). Numbers are copied from that frame.
  const double R = 69911000;
  kepler::OrbitShape sh;
  sh.valid = true; sh.a = 1044707790.4861946; sh.e = 0.80280323085043759;
  sh.P = {-0.73259870551870854, 0.61930133026301259, 0.28242697995548449};
  sh.Q = {-0.68055793183974622, -0.65924257899780192, -0.31975009530308868};
  const Vec3 cam_rel{104437140.08117676, -831755136.17993164, -32911667.140319824};
  cam::Basis b;
  b.fwd = {-0.12448820653070317, 0.99144523773075166, 0.039230434815104187};
  b.right = {0.98985372244042413, 0.12136447890047564, 0.073893649470382169};
  b.up = {-0.068500325587581679, -0.048031279831263707, 0.99649420547846956};
  const double fov = 0.69813170079773179;
  auto screen_f = [&](Vec3 d, double& x, double& y) { return cam::project(b, d, fov, kW, kH, x, y); };
  double worst = 0;
  for (const double E0 : {-2.2566177803885155, 0.0, 1.0, 2.0}) {
    const auto line = orbit_line::cut_behind_sphere(orbit_line::build(sh, {0, 0, 0}, E0, cam_rel, b, fov, kW, kH, 0.25, R), cam_rel, R);
    REQUIRE(!line.empty());
    for (int k = 0; k < 40000; ++k) {
      const Vec3 p = sh.point(2 * M_PI * k / 40000) - cam_rel;
      const double dn = norm(p);
      const cam::Hit h = cam::ray_sphere(cam_rel, (1.0 / dn) * p, 1.0001 * R);
      double x = 0, y = 0;
      if ((h.hit && h.t < dn) || !screen_f(p, x, y) || !inside(x, y)) continue;
      // distance to the drawn polyline (screen space)
      double best = 1e30;
      for (size_t i = 0; i + 1 < line.size(); ++i) {
        if (line[i + 1].start) continue;
        double ax, ay, bx, by;
        if (!screen_f(line[i].p, ax, ay) || !screen_f(line[i + 1].p, bx, by)) continue;
        const double dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy, t = l2 > 0 ? std::clamp(((x - ax) * dx + (y - ay) * dy) / l2, 0.0, 1.0) : 0.0;
        best = std::min(best, std::hypot(x - ax - t * dx, y - ay - t * dy));
      }
      worst = std::max(worst, best);
    }
  }
  MESSAGE("worst distance of a visible orbit point from the drawn line " << worst << " px");
  CHECK(worst < 1.0);
}
