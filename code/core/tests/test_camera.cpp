#include <doctest/doctest.h>

#include <cmath>
#include <initializer_list>

#include "ohop/camera.hpp"
#include "ohop/half.hpp"

using namespace ohop;
using namespace ohop::cam;

TEST_CASE("centre pixel looks along fwd, edge pixel at fov/2") {
  const Basis b;  // fwd +z, right +x, up +y
  const int W = 1600, H = 900;
  const double fov = 60.0 * M_PI / 180.0;
  const Vec3 c = pixel_ray(b, 0.5 * W, 0.5 * H, W, H, fov);
  CHECK(c.z == doctest::Approx(1.0).epsilon(1e-12));
  CHECK(std::abs(c.x) < 1e-12);
  const Vec3 top = pixel_ray(b, 0.5 * W, 0.0, W, H, fov);  // top edge, y down in the image so +up
  CHECK(std::acos(dot(top, b.fwd)) == doctest::Approx(0.5 * fov).epsilon(1e-12));
  CHECK(top.y > 0);
  const Vec3 right = pixel_ray(b, W, 0.5 * H, W, H, fov);
  CHECK(right.x > 0);
  CHECK(norm(right) == doctest::Approx(1.0).epsilon(1e-12));
}

TEST_CASE("sphere pixel radius: R/d = 1/2 and fov 60 deg fills the half height exactly") {
  const int H = 1080;
  CHECK(sphere_pixel_radius(1.0, 2.0, 60.0 * M_PI / 180.0, H) == doctest::Approx(0.5 * H).epsilon(1e-12));
  CHECK(sphere_angular_radius(1.0, 2.0) == doctest::Approx(M_PI / 6).epsilon(1e-12));
}

TEST_CASE("ray_sphere: head-on, grazing, miss, inside") {
  Hit h = ray_sphere({0, 0, -5}, {0, 0, 1}, 1.0);
  CHECK(h.hit);
  CHECK(h.t == doctest::Approx(4.0));
  const double a = sphere_angular_radius(1.0, 5.0);
  CHECK(ray_sphere({0, 0, -5}, {std::sin(a * 0.999), 0, std::cos(a * 0.999)}, 1.0).hit);
  CHECK_FALSE(ray_sphere({0, 0, -5}, {std::sin(a * 1.001), 0, std::cos(a * 1.001)}, 1.0).hit);
  CHECK_FALSE(ray_sphere({0, 0, -5}, {0, 0, -1}, 1.0).hit);  // sphere behind
  h = ray_sphere({0, 0, 0}, {0, 0, 1}, 1.0);                 // inside: exit point, hit = false for an outside-only caster
  CHECK_FALSE(h.hit);
}

TEST_CASE("half to float") {
  CHECK(half_to_float(0x3C00) == 1.0f);
  CHECK(half_to_float(0x0000) == 0.0f);
  CHECK(half_to_float(0xC000) == -2.0f);
  CHECK(half_to_float(0x3800) == 0.5f);
  CHECK(half_to_float(0x7BFF) == 65504.0f);
  CHECK(std::isinf(half_to_float(0x7C00)));
  CHECK(half_to_float(0x0001) == doctest::Approx(5.9604645e-8f));  // smallest subnormal
}

TEST_CASE("look_at: fwd points at the target, basis orthonormal, right x up = -fwd (right-handed camera)") {
  for (Vec3 p : {Vec3{3, 1, 2}, Vec3{-5, 4, -1}, Vec3{0, 0, 7}, Vec3{0, 0, -7}, Vec3{1e-3, 0, 9}}) {
    const Basis b = look_at(p, {0, 0, 0});
    const Vec3 want = normalize(-1.0 * p);
    CHECK(norm(b.fwd - want) < 1e-12);
    CHECK(std::abs(dot(b.fwd, b.right)) < 1e-12);
    CHECK(std::abs(dot(b.fwd, b.up)) < 1e-12);
    CHECK(std::abs(dot(b.right, b.up)) < 1e-12);
    CHECK(norm(cross(b.right, b.up) + b.fwd) < 1e-12);
    CHECK(norm(b.up) == doctest::Approx(1.0).epsilon(1e-12));
  }
  // north (+z) is up on screen when the camera is not on the pole
  CHECK(look_at({5, 0, 1}, {0, 0, 0}).up.z > 0);
}

#include "ohop/skymap.hpp"

TEST_CASE("sky mapping: ICRF equirectangular, RA 0h at the centre, +z on the top row") {
  double u, v;
  sky::dir_to_uv({1, 0, 0}, u, v);
  CHECK(u == doctest::Approx(0.5));
  CHECK(v == doctest::Approx(0.5));
  sky::dir_to_uv({0, 1, 0}, u, v);  // RA 6h: a quarter of the way from the left
  CHECK(u == doctest::Approx(0.25));
  sky::dir_to_uv({0, -1, 0}, u, v);
  CHECK(u == doctest::Approx(0.75));
  sky::dir_to_uv({-1, 0, 0}, u, v);  // RA 12h: the seam
  CHECK((u < 1e-9 || u > 1 - 1e-9));
  sky::dir_to_uv({0, 0, 1}, u, v);
  CHECK(v == doctest::Approx(0.0).epsilon(1e-9));
  sky::dir_to_uv({0, 0, -1}, u, v);
  CHECK(v == doctest::Approx(1.0));
  // round trip
  const Vec3 d = normalize(Vec3{0.3, -0.7, 0.4});
  sky::dir_to_uv(d, u, v);
  CHECK(norm(sky::uv_to_dir(u, v) - d) < 1e-12);
}

TEST_CASE("project is the inverse of pixel_ray") {
  const cam::Basis b = cam::look_at({3, -2, 1}, {0, 0, 0});
  const int w = 1280, h = 720;
  for (const double fov : {0.1, 5.0, 40.0, 100.0}) {
    for (int k = 0; k < 50; ++k) {
      const double x = 7.3 + 24.1 * k, y = 3.1 + 13.7 * k;
      const Vec3 d = 123.0 * cam::pixel_ray(b, x, y, w, h, fov * M_PI / 180);
      double px = 0, py = 0;
      REQUIRE(cam::project(b, d, fov * M_PI / 180, w, h, px, py));
      CHECK(std::abs(px - x) < 1e-6);
      CHECK(std::abs(py - y) < 1e-6);
    }
  }
  double px = 0, py = 0;
  CHECK_FALSE(cam::project(b, -1.0 * b.fwd, 0.7, w, h, px, py));  // behind the camera
}

// A mirrored camera is invisible to every self-consistent CPU/GPU test; only a real-world fact catches it (found with the Earth texture:
// Australia drawn with New Zealand on its WEST side). Two facts: seen from outside with north up, east is to the right; seen from inside
// (the sky), looking at RA 0h with north up, increasing right ascension is to the LEFT.
TEST_CASE("handedness: east is right from outside, right ascension grows to the left from inside") {
  const int w = 1000, h = 800;
  const double fov = 0.7;
  double px = 0, py = 0;
  const cam::Basis out = cam::look_at({10, 0, 0}, {0, 0, 0});  // above the prime meridian, north up
  REQUIRE(cam::project(out, Vec3{0, 1, 0} - Vec3{10, 0, 0}, fov, w, h, px, py));  // a point 1 unit east of the sub-camera point
  CHECK(px > 0.5 * w);
  REQUIRE(cam::project(out, Vec3{0, 0, 1} - Vec3{10, 0, 0}, fov, w, h, px, py));  // north is up the image (small y)
  CHECK(py < 0.5 * h);
  const cam::Basis in = cam::look_at({0, 0, 0}, {1, 0, 0});    // the sky towards RA 0h
  REQUIRE(cam::project(in, normalize(Vec3{1, 0.05, 0}), fov, w, h, px, py));  // RA slightly above 0h
  CHECK(px < 0.5 * w);
  // and the basis is a proper right-handed camera frame: right x up = -fwd (x right, y up, looking down -z in the camera frame)
  CHECK(norm(cross(in.right, in.up) + in.fwd) < 1e-12);
}
