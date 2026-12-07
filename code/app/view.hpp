#pragma once
// Builds the shader's SceneParams from CPU-side camera maths (double precision), uploading float in units of the sphere radius.
#include <cmath>

#include "gfx/renderer.hpp"
#include "ohop/camera.hpp"

namespace ohop {

struct ViewSettings {
  double dist = 3.0;                 // camera distance from the body centre, in body radii
  double az_deg = 30, el_deg = 20;   // camera direction seen from the body
  double fov_deg = 40;               // vertical
  bool unlit = false;                // white disc on black (measurements)
  Vec3 sun = normalize(Vec3{1.0, 0.3, 0.5});
  double albedo = 0.5, irradiance = 1.0;
  double sky_gain = 1.0;             // arbitrary units: the map has no absolute scale; 1 keeps the sky far dimmer than a sunlit planet
  double sky_texel_angle = 0;        // rad; 0 = no sky (set from Renderer::sky_texel_angle() once a map is loaded)
};

inline Vec3 orbit_position(double dist, double az_deg, double el_deg) {
  const double a = az_deg * M_PI / 180, e = el_deg * M_PI / 180;
  return {dist * std::cos(e) * std::cos(a), dist * std::cos(e) * std::sin(a), dist * std::sin(e)};
}

// One sphere of radius 1 at the origin, the camera at `pos` (units of the radius): the P1 view, used by the selftest and --legacy-view.
// Not moving (beta = 0), no Doppler, no aberration.
inline gfx::SceneParams make_params(const cam::Basis& b, Vec3 pos, double fov_rad, int w, int h, const ViewSettings& v) {
  gfx::SceneParams p{};
  for (auto& r : p.rings) r.pole[3] = -1.0f;  // no rings
  p.gain[0] = 1.0f;                           // physical: no object gain
  auto put = [](float* d, Vec3 x, float wv = 0) { d[0] = float(x.x); d[1] = float(x.y); d[2] = float(x.z); d[3] = wv; };
  put(p.fwd, b.fwd);
  put(p.right, b.right);
  put(p.up, b.up);
  p.view[0] = float(std::tan(0.5 * fov_rad));
  p.view[1] = float(w);
  p.view[2] = float(h);
  p.skyp[0] = float(v.sky_gain);
  p.skyp[1] = float(v.sky_texel_angle);
  p.skyp[2] = 0;  // no aberration, no Doppler
  put(p.motion, {0, 0, 1}, 0);
  p.motion2[0] = 1; p.motion2[1] = 1; p.motion2[2] = 0; p.motion2[3] = 1;
  const double d = norm(pos);
  if (d <= 1.0) { p.motion2[3] = 0; return p; }  // inside the sphere (or at its centre): sky only
  const Vec3 c = (-1.0 / d) * pos;
  put(p.bodies[0].dir, c, float(d));
  p.bodies[0].phys[0] = 1.0f;
  p.bodies[0].phys[1] = float(v.albedo);
  p.bodies[0].phys[2] = v.unlit ? 1.0f : 0.0f;
  p.bodies[0].phys[3] = 5772.0f;
  put(p.bodies[0].sun, v.sun, float(v.irradiance));
  put(p.bodies[0].obs, c, 1.0f);
  return p;
}

inline gfx::SceneParams make_params(const ViewSettings& v, int w, int h) {
  const Vec3 pos = orbit_position(v.dist, v.az_deg, v.el_deg);
  return make_params(cam::look_at(pos, {0, 0, 0}), pos, v.fov_deg * M_PI / 180, w, h, v);
}

}  // namespace ohop
