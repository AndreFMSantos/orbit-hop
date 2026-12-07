// Oracles for the view rules: a view's extent fits the window whatever its shape, the views are told apart by log distance, the orbit-line fade is
// continuous, and a click is told from a drag.
#include <algorithm>
#include <cmath>
#include <doctest/doctest.h>

#include "ohop/camera.hpp"
#include "ohop/views.hpp"

using namespace ohop;

namespace {
// Pixel of the tangent points of a sphere of radius E at distance d on the image axes: the extreme points the disc reaches on the horizontal and vertical axes
bool silhouette_inside(double E, double d, double fov_y, int w, int h) {
  const double a = std::asin(E / d);
  const cam::Basis b;
  double px, py;
  for (const double s : {-1.0, 1.0}) {
    const Vec3 dx{s * std::sin(a), 0, std::cos(a)}, dy{0, s * std::sin(a), std::cos(a)};
    if (!cam::project(b, dx, fov_y, w, h, px, py) || px < 0 || px > w) return false;
    if (!cam::project(b, dy, fov_y, w, h, px, py) || py < 0 || py > h) return false;
  }
  return true;
}
}  // namespace

TEST_CASE("fit_distance contains the extent at every window shape and is tight on the limiting dimension") {
  const double fov = 40.0 * M_PI / 180;
  struct Shape { int w, h; };
  for (const Shape& sh : {Shape{2560, 1440}, Shape{1000, 1000}, Shape{810, 1440}, Shape{3440, 1440}, Shape{200, 1440}}) {
    const double aspect = double(sh.w) / sh.h, E = 4.5e12;
    const double d = views::fit_distance(E, fov, aspect);
    CHECK_MESSAGE(silhouette_inside(E, d, fov, sh.w, sh.h), sh.w << "x" << sh.h);
    // tight: the margin is the only air on the limiting dimension (the sphere would not fit at d / 1.1)
    CHECK_FALSE(silhouette_inside(E, d / 1.1, fov, sh.w, sh.h));
  }
}

TEST_CASE("fit_distance is proportional to the extent and shrinks with a wider field") {
  const double a = views::fit_distance(1e9, 0.7, 16.0 / 9), b = views::fit_distance(3e9, 0.7, 16.0 / 9);
  CHECK(b / a == doctest::Approx(3.0).epsilon(1e-12));
  CHECK(views::fit_distance(1e9, 1.2, 16.0 / 9) < a);
  CHECK(views::fit_distance(1e9, 0.7, 9.0 / 16) > a);  // a portrait window is limited by its width
}

TEST_CASE("classify picks the view nearest in log distance") {
  const views::Distances v{2e7, 1.2e9, 4e12};
  CHECK(views::classify(2e7, v) == views::View::Planet);
  CHECK(views::classify(1e8, v) == views::View::Planet);   // below sqrt(2e7 x 1.2e9) = 1.5e8
  CHECK(views::classify(2e8, v) == views::View::Moons);
  CHECK(views::classify(1.2e9, v) == views::View::Moons);
  CHECK(views::classify(3e10, v) == views::View::Moons);   // below sqrt(1.2e9 x 4e12) = 6.9e10
  CHECK(views::classify(1e11, v) == views::View::System);
  CHECK(views::classify(1e13, v) == views::View::System);
  const views::Distances none{2e7, 0, 4e12};               // no moons: only planet and system
  CHECK(views::classify(1e8, none) == views::View::Planet);
  CHECK(views::classify(1e11, none) == views::View::System);
  for (const double d : {1e7, 1e9, 1e11}) CHECK(views::classify(d, none) != views::View::Moons);
}

TEST_CASE("line_fade is continuous, 0..1, full in its own view and off in the others") {
  for (const views::Distances& v : {views::Distances{2e7, 1.2e9, 4e12}, views::Distances{2.1e8, 5.9e9, 4e12}, views::Distances{2e7, 0, 4e12}}) {
    const double lo = v.planet * 0.5, hi = v.system * 2;
    views::LineFade prev = views::line_fade(lo, v);
    double worst = 0;
    for (int i = 1; i <= 4000; ++i) {
      const double d = lo * std::pow(hi / lo, i / 4000.0);
      const views::LineFade f = views::line_fade(d, v);
      CHECK(f.moons >= 0); CHECK(f.moons <= 1); CHECK(f.system >= 0); CHECK(f.system <= 1);
      worst = std::max({worst, std::abs(f.moons - prev.moons), std::abs(f.system - prev.system)});
      prev = f;
    }
    CHECK(worst < 0.02);  // 4000 steps over the whole zoom: a pop would be a jump of order 1
    CHECK(views::line_fade(v.planet, v).moons == 0.0);
    CHECK(views::line_fade(v.planet, v).system == 0.0);
    CHECK(views::line_fade(v.system, v).system == 1.0);
    CHECK(views::line_fade(v.system, v).moons == 0.0);
    if (v.moons > 0) { CHECK(views::line_fade(v.moons, v).moons == 1.0); CHECK(views::line_fade(v.moons, v).system == 0.0); }
    else CHECK(views::line_fade(std::sqrt(v.planet * v.system), v).moons == 0.0);
  }
}

TEST_CASE("the transition distance is monotonic, log-eased, and exact at both ends") {
  for (const auto& [a, b] : {std::pair{2e7, 4e12}, std::pair{4e12, 2e7}}) {
    double prev = a;
    for (int i = 0; i <= 100; ++i) {
      const double d = views::eased_distance(a, b, i / 100.0);
      CHECK(((b > a) ? d >= prev * (1 - 1e-12) : d <= prev * (1 + 1e-12)));
      prev = d;
    }
    CHECK(views::eased_distance(a, b, 0) == doctest::Approx(a).epsilon(1e-12));
    CHECK(views::eased_distance(a, b, 1) == doctest::Approx(b).epsilon(1e-12));
    CHECK(views::eased_distance(a, b, 0.5) == doctest::Approx(std::sqrt(a * b)).epsilon(1e-12));  // half-way in log distance
  }
}

TEST_CASE("a click moves under 4 px and does not start over the UI") {
  views::ClickTracker t;
  t.press(100, 100, false); CHECK(t.release(102, 103));        // 3.6 px
  t.press(100, 100, false); t.move(110, 100); CHECK_FALSE(t.release(100, 100));  // wandered and came back: a drag
  t.press(100, 100, false); CHECK_FALSE(t.release(104.5, 100));                  // 4.5 px
  t.press(100, 100, true); CHECK_FALSE(t.release(100, 100));   // started over a panel
  CHECK_FALSE(t.release(100, 100));                            // a release without a press is nothing
}

TEST_CASE("a click cancelled by a focus loss is not a click, and the tolerance scales") {
  views::ClickTracker t;
  t.press(10, 10, false); t.cancel(); CHECK_FALSE(t.release(10, 10));
  t.tol = views::kClickPx * 2;  // content scale 2
  t.press(0, 0, false); CHECK(t.release(7, 0));
  t.press(0, 0, false); CHECK_FALSE(t.release(9, 0));
}

TEST_CASE("fit_points is exact with margin 1 and contains the points at every longitude") {
  const double fov = 0.7;
  const Vec3 fx{1, 0, 0}, fy{0, 1, 0}, fz{0, 0, 1};
  std::vector<Vec3> ring;
  for (int k = 0; k < 720; ++k) ring.push_back(3e9 * Vec3{std::cos(k * M_PI / 360), 0.5 * std::sin(k * M_PI / 360), 0.0});  // an ellipse
  for (const double aspect : {16.0 / 9, 1.0, 9.0 / 16}) for (const double lat : {0.0, 0.4, -1.2, 1.5}) {
    const int W = 1000, H = int(1000 / aspect);
    const double d = views::fit_points(ring, fx, fy, fz, lat, fov, aspect, 1.0, 720), dm = views::fit_points(ring, fx, fy, fz, lat, fov, aspect);
    double worst = 0, worst_m = 0;
    for (int k = 0; k < 720; ++k) {
      const double lon = 2 * M_PI * (k + 0.5) / 720, cl = std::cos(lat);
      const Vec3 u = cl * std::cos(lon) * fx + cl * std::sin(lon) * fy + std::sin(lat) * fz;
      cam::Basis b;
      b.fwd = -1.0 * u;
      b.right = -std::sin(lon) * fx + std::cos(lon) * fy;
      b.up = -std::sin(lat) * (std::cos(lon) * fx + std::sin(lon) * fy) + std::cos(lat) * fz;
      for (const Vec3& p : ring) for (const auto& [dist, w] : {std::pair{d, &worst}, std::pair{dm, &worst_m}}) {
        double px, py;
        REQUIRE(cam::project(b, p - dist * u, fov, W, H, px, py));
        *w = std::max({*w, std::abs(px - 0.5 * W) / (0.5 * W), std::abs(py - 0.5 * H) / (0.5 * H)});
      }
    }
    CHECK(worst <= 1.0 + 1e-3);           // contains at the sampled longitudes (the fit samples 720 of them here)
    CHECK(worst >= 1.0 - 2e-3);           // and touches the edge: it is the smallest such distance
    CHECK(worst_m < 0.95);                // the default 8 % margin leaves air
  }
}
