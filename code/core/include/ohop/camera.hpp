#pragma once
// Pinhole camera maths shared by the CPU (tests, intercept solver) and mirrored in shaders/*.glsl.
// Image convention: x to the right, y DOWN (like pixel rows); the camera basis is fwd, right, up.
#include <cmath>

#include "vec3.hpp"

namespace ohop::cam {

struct Basis {
  Vec3 fwd{0, 0, 1}, right{1, 0, 0}, up{0, 1, 0};
};

// camera at `eye` looking at `target`, +z (ICRF north) towards the top of the screen; right-handed camera frame: right x up = -fwd
inline Basis look_at(Vec3 eye, Vec3 target, Vec3 world_up = {0, 0, 1}) {
  Basis b;
  b.fwd = normalize(target - eye);
  Vec3 r = cross(b.fwd, world_up);
  if (norm(r) < 1e-9) r = cross(b.fwd, {0, 1, 0});  // looking along the pole: pick another reference
  b.right = normalize(r);
  b.up = cross(b.right, b.fwd);
  return b;
}

// focal length in pixels for a vertical field of view
inline double focal_px(double fov_y, int h) { return 0.5 * h / std::tan(0.5 * fov_y); }

// unit direction of the ray through the point (px, py) of a w x h image (pixel centres at +0.5)
inline Vec3 pixel_ray(const Basis& b, double px, double py, int w, int h, double fov_y) {
  const double f = focal_px(fov_y, h);
  const double x = px - 0.5 * w, y = 0.5 * h - py;
  return normalize(f * b.fwd + x * b.right + y * b.up);
}

// pixel (px, py) of the direction `d` (not necessarily unit) in a w x h image; false if the direction is behind the camera (z <= 0)
inline bool project(const Basis& b, Vec3 d, double fov_y, int w, int h, double& px, double& py) {
  const double z = dot(d, b.fwd);
  if (z <= 0) return false;
  const double f = focal_px(fov_y, h);
  px = 0.5 * w + f * dot(d, b.right) / z;
  py = 0.5 * h - f * dot(d, b.up) / z;
  return true;
}

// angular radius of a sphere of radius R seen from distance d (centre to eye); needs d > R
inline double sphere_angular_radius(double R, double d) { return std::asin(R / d); }

// radius in pixels of the silhouette when the sphere is at the image centre (there it is a circle)
inline double sphere_pixel_radius(double R, double d, double fov_y, int h) {
  return focal_px(fov_y, h) * std::tan(sphere_angular_radius(R, d));
}

struct Hit {
  bool hit = false;
  double t = 0;
};

// first intersection with the sphere of radius R centred at the origin, for a ray o + t dir (dir unit) seen from OUTSIDE; hit = false if inside or behind
inline Hit ray_sphere(Vec3 o, Vec3 dir, double R) {
  const double b = dot(o, dir), c = dot(o, o) - R * R;
  if (c <= 0) return {};
  const Vec3 h = o - b * dir;  // closest-approach vector: R^2 - |h|^2 avoids the cancellation in b^2 - c (see shaders/scene.frag)
  const double disc = R * R - dot(h, h);
  if (b >= 0 || disc < 0) return {};
  // numerically stable root: q = -(b + sign(b) sqrt(disc)), t0 = q (since a = 1) -> t = c / q
  const double q = -b + std::sqrt(disc);  // b < 0 here: no cancellation
  return {true, c / q};
}

}  // namespace ohop::cam
