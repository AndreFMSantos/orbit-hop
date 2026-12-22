#include "selftest.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <random>

#include <chrono>
#include <functional>

#include "body_facts.hpp"
#include "data_dir.hpp"
#include "gfx/offscreen.hpp"
#include "ohop/exr_loader.hpp"
#include "ohop/camera.hpp"
#include "ohop/blackbody_colour.hpp"
#include "ohop/atmosphere.hpp"
#include "ohop/eclipse.hpp"
#include "ohop/pq.hpp"
#include "ohop/rings.hpp"
#include "ohop/lighttime.hpp"
#include "ohop/orbit_conic.hpp"
#include "ohop/views.hpp"
#include "ohop/quat.hpp"
#include "ohop/relativity.hpp"
#include "overlay.hpp"
#include "route_player.hpp"
#include "session.hpp"
#include "start.hpp"
#include "surface_loader.hpp"
#include "ui.hpp"
#include "ohop/events.hpp"
#include "body_facts.hpp"
#include "view.hpp"

using namespace ohop;

namespace {
int g_fail = 0;
void report(bool ok, const char* name, const char* fmt, ...) __attribute__((format(printf, 3, 4)));
void report(bool ok, const char* name, const char* fmt, ...) {
  char buf[256];
  va_list ap;
  va_start(ap, fmt);
  std::vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  std::printf("%s %-28s %s\n", ok ? "PASS" : "FAIL", name, buf);
  if (!ok) ++g_fail;
}

void test_aberration_sky(gfx::Offscreen& off, const sky::Skymap& map);

double srgb(double c) {
  c = std::clamp(c, 0.0, 1.0);
  return c <= 0.0031308 ? 12.92 * c : 1.055 * std::pow(c, 1 / 2.4) - 0.055;
}

// Silhouette radius of an unlit sphere at the image centre: GPU pixel count vs the closed form f tan(asin(R/d)).
void test_silhouette(gfx::Offscreen& off) {
  struct Case { double fov, dist; };
  const Case cases[] = {{120, 1.2}, {120, 2}, {120, 5}, {40, 5}, {40, 20}, {40, 100}, {40, 400}};
  const int W = 1920, H = 1080;
  for (const Case& cs : cases) {
    ViewSettings v;
    v.unlit = true;
    v.dist = cs.dist;
    v.fov_deg = cs.fov;
    const gfx::Shot s = off.render(make_params(v, W, H), 1.0f, W, H);
    size_t area = 0;
    for (size_t i = 0; i < size_t(W) * H; ++i) area += s.hdr[4 * i] > 0.5f;
    const double measured = std::sqrt(double(area) / M_PI);
    const double expected = cam::sphere_pixel_radius(1.0, cs.dist, cs.fov * M_PI / 180, H);
    report(std::abs(measured - expected) < 0.5, "silhouette radius", "fov %3.0f d %6.1f: %9.3f px vs %9.3f px (diff %+.3f)", cs.fov, cs.dist, measured, expected, measured - expected);
  }
}

// Session -> shader parameters for real bodies: metre-scale radii and distances must reach the GPU as the same silhouette f tan(asin(R/d)),
// including the 0.1 degree minimum field of view at 2000 radii (the float-precision corner of the design).
void test_session_silhouette(gfx::Offscreen& off) {
  struct Case { const char* body; double dist, fov; };
  const Case cases[] = {{"sun", 4, 40}, {"moon", 1.5, 120}, {"jupiter", 3, 60}, {"neptune", 30, 40}, {"pluto", 400, 5}, {"neptune", 2000, 0.1}, {"earth", 2000, 0.1}};
  const int W = 1920, H = 1080;
  for (const Case& cs : cases) {
    Session s;
    s.body = bodies::find(cs.body);
    s.set_distance_radii(cs.dist);
    s.cam.yaw = 0; s.cam.pitch = 0;
    s.fov_deg = cs.fov;
    Scene sc = s.scene(W, H);
    // only this body, unlit: a white disc on black, whatever the side facing the Sun
    sc.params.bodies[0] = sc.params.bodies[size_t(s.body)];
    sc.params.bodies[0].phys[2] = 1.0f;
    sc.params.motion2[3] = 1.0f;
    sc.params.cull[0] = 0;  // the array was rewritten by hand: draw bodies[0] itself, not the session's culled list
    sc.params.skyp[1] = 0;
    const gfx::Shot shot = off.render(sc.params, 1.0f, W, H);
    size_t area = 0;
    for (size_t i = 0; i < size_t(W) * H; ++i) area += shot.hdr[4 * i] > 0.5f;
    const double measured = std::sqrt(double(area) / M_PI);
    const double expected = cam::sphere_pixel_radius(1.0, cs.dist, cs.fov * M_PI / 180, H);
    report(std::abs(measured - expected) < 0.5, "session silhouette", "%-8s d %6.1f R fov %5.1f: %9.3f px vs %9.3f px (diff %+.3f)", cs.body, cs.dist, cs.fov, measured, expected, measured - expected);
  }
}

// Lit sphere from an arbitrary orientation: every sampled pixel against the double-precision CPU ray cast.
void test_parity(gfx::Offscreen& off) {
  const int W = 1280, H = 720;
  ViewSettings v;
  v.dist = 2.5;
  v.fov_deg = 70;
  const Vec3 pos = orbit_position(v.dist, 217, -33);
  v.sun = normalize(normalize(pos) + 0.6 * Vec3{0.3, -0.8, 0.5});  // lights the visible cap (a sun behind the sphere would compare 0 with 0)
  cam::Basis b = cam::look_at(pos, {0, 0, 0});
  const quat::Q q = quat::from_axis_angle({0.3, -0.5, 0.8}, 0.4);  // roll/pitch the view so the centre ray is NOT at the sphere
  b.fwd = quat::rotate(q, b.fwd);
  b.right = quat::rotate(q, b.right);
  b.up = quat::rotate(q, b.up);
  const double fov = v.fov_deg * M_PI / 180;
  const gfx::Shot s = off.render(make_params(b, pos, fov, W, H, v), 1.0f, W, H);
  std::mt19937 rng(7);
  int checked = 0, hits = 0, bad = 0, skipped = 0, bright = 0;
  double worst = 0;
  for (int k = 0; k < 20000; ++k) {
    const int x = int(rng() % W), y = int(rng() % H);
    const Vec3 dir = cam::pixel_ray(b, x + 0.5, y + 0.5, W, H, fov);
    const double miss = norm(cross(pos, dir));  // distance of the ray to the centre
    if (std::abs(miss - 1.0) < 2e-3) { ++skipped; continue; }  // float vs double may disagree about hit/miss exactly at the limb
    double want = 0;
    const cam::Hit h = cam::ray_sphere(pos, dir, 1.0);
    if (h.hit) {
      const Vec3 n = normalize(pos + h.t * dir);
      want = v.albedo * v.irradiance * std::max(dot(n, v.sun), 0.0);
      ++hits;
    }
    bright += want > 0.1;
    const double got = s.hdr[4 * (size_t(y) * W + x)];
    worst = std::max(worst, std::abs(got - want));
    if (std::abs(got - want) > 1.5e-3) ++bad;
    ++checked;
  }
  report(bad == 0 && hits > 1000 && bright > 500, "CPU/GPU parity (lit)", "%d pixels, %d on the sphere (%d with value > 0.1), %d near the limb skipped, worst |diff| %.2e, %d bad", checked, hits, bright, skipped, worst, bad);
}

// Tone-map pass against highlight roll-off + sRGB formula.
void test_tonemap(gfx::Offscreen& off) {
  auto rolloff = [](double x) {
    constexpr double k = 0.65, span = 1.0 - k;
    if (x <= 0.0) return 0.0;
    if (x < k) return x;
    const double t = x - k;
    return k + (span * t) / (span + t);
  };
  const int W = 640, H = 360;
  ViewSettings v;
  v.dist = 3;
  for (float exposure : {0.5f, 1.0f, 2.0f, 8.0f}) {
    const gfx::Shot s = off.render(make_params(v, W, H), exposure, W, H);
    int worst = 0;
    for (size_t i = 0; i < size_t(W) * H; i += 7) {
      for (int c = 0; c < 3; ++c) {
        const int want = int(std::lround(255.0 * srgb(rolloff(double(s.hdr[4 * i + c]) * exposure))));
        worst = std::max(worst, std::abs(want - int(s.ldr[4 * i + c])));
      }
    }
    report(worst <= 1, "tone-map vs sRGB", "exposure %.1f: worst difference %d levels", exposure, worst);
  }
}
// Sky map: GPU texture sampling against the CPU bilinear sampler (bhs/ohop::sky::sample), at lod 0, across the RA seam and near the pole.
// GPU bilinear weights have 8 fractional bits, so the allowed difference is (range of the 4 texels)/128 + half-float rounding + the pole conditioning below.
void test_sky(gfx::Offscreen& off) {
  const std::string path = data_path("sky/starmap_2020_8k.exr");
  sky::Skymap map;
  std::string err;
  const auto t0 = std::chrono::steady_clock::now();
  if (!sky::load_exr_half(path, map, &err)) {
    std::printf("SKIP sky map                     %s (run code/tools/fetch_data.sh, or set OHOP_DATA)\n", err.c_str());
    return;
  }
  const double load_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  const auto t1 = std::chrono::steady_clock::now();
  off.load_sky(map);
  const double up_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t1).count();
  std::printf("info  sky %dx%d: EXR read %.2f s, upload + mip chain %.2f s\n", map.w, map.h, load_s, up_s);

  const int W = 1280, H = 720;
  struct Case { const char* name; Vec3 dir; };
  const Case cases[] = {{"RA 0h (centre)", {1, 0, 0}}, {"RA 12h (seam)", {-1, 0.02, 0.01}}, {"dec +86 (pole)", normalize(Vec3{0.05, 0.02, 1})}, {"generic", normalize(Vec3{0.3, -0.7, 0.4})}};
  for (const Case& cs : cases) {
    ViewSettings v;
    v.sky_gain = 1.0;  // the CPU reference is the raw map
    v.fov_deg = 8;  // pixel angle 1.9e-4 rad < texel angle 7.7e-4 rad: lod 0
    v.sky_texel_angle = off.sky_texel_angle();
    const cam::Basis b = cam::look_at({0, 0, 0}, cs.dir);  // camera at the sphere centre: no sphere, pure sky
    const double fov = v.fov_deg * M_PI / 180;
    const gfx::Shot s = off.render(make_params(b, {0, 0, 0}, fov, W, H, v), 1.0f, W, H);
    std::mt19937 rng(3);
    int bad = 0, n = 0;
    double worst_rel = 0, sum = 0;
    for (int k = 0; k < 4000; ++k) {
      const int x = int(rng() % W), y = int(rng() % H);
      const Vec3 d = cam::pixel_ray(b, x + 0.5, y + 0.5, W, H, fov);
      const Vec3 want = sky::sample(map, d);
      double u, vv;
      sky::dir_to_uv(d, u, vv);
      const double fx = u * map.w - 0.5, fy = vv * map.h - 0.5;
      const int ix = int(std::floor(fx)), iy = int(std::floor(fy));
      double lo = 1e30, hi = -1e30;
      for (int dy = 0; dy < 2; ++dy)
        for (int dx = 0; dx < 2; ++dx) { const double r = sky::texel(map, ix + dx, iy + dy).x; lo = std::min(lo, r); hi = std::max(hi, r); }
      const double got = s.hdr[4 * (size_t(y) * W + x)];
      // Positional conditioning: the shader forms u from atan(y, x) of a float direction (error ~1.5e-7 per component), so near the pole,
      // where the components are small, u moves by 1.5e-7 / cos(dec) / 2pi: a bilinear gradient of at most (hi - lo) per texel turns that into error.
      const double cosdec = std::sqrt(std::max(1e-18, 1.0 - d.z * d.z));
      const double pos_err_texel = 1.5e-7 / cosdec / (2.0 * M_PI) * map.w;
      const double tol = (hi - lo) * (1.0 / 128.0 + pos_err_texel) + 1.5e-3 * std::abs(want.x) + 1e-6;
      const double diff = std::abs(got - want.x);
      bad += diff > tol;
      worst_rel = std::max(worst_rel, diff / std::max(tol, 1e-12));
      sum += want.x;
      ++n;
    }
    report(bad == 0 && sum > 0, "sky GPU vs CPU bilinear", "%-15s %d samples, mean value %.4f, worst diff/tolerance %.2f, %d outside", cs.name, n, sum / n, worst_rel, bad);
  }
  test_aberration_sky(off, map);
}

// ---- relativity on the GPU: every effect against an independent CPU oracle --------------------------------------------------------------------
void set_motion(gfx::SceneParams& p, const rel::Motion& m, int flags) {
  p.motion[0] = float(m.bhat.x); p.motion[1] = float(m.bhat.y); p.motion[2] = float(m.bhat.z); p.motion[3] = float(m.eta);
  p.motion2[0] = float(m.gamma()); p.motion2[1] = float(m.one_minus_beta()); p.motion2[2] = float(m.beta());
  p.skyp[2] = float(flags);
}

// one sphere (radius 1) in the REST-frame direction c at distance `dist`, the camera looking at where it appears
struct SphereScene {
  gfx::SceneParams p{};
  cam::Basis b;
  Vec3 cobs;
  double Dgeo = 1, Dcol = 1;
  double fov = 0;
};
SphereScene make_sphere_scene(Vec3 c, double dist, double fov_deg, const rel::Motion& m, int flags, int W, int H, bool lit_unit = true, double sky_texel = 0) {
  SphereScene s;
  s.fov = fov_deg * M_PI / 180;
  const bool aber = (flags & 1) != 0 && m.eta != 0;
  s.cobs = aber ? rel::to_observer(c, m) : c;
  s.Dgeo = aber ? rel::doppler_obs(s.cobs, m) : 1.0;
  s.Dcol = m.eta != 0 ? rel::doppler_obs(s.cobs, m) : 1.0;
  s.b = cam::look_at({0, 0, 0}, s.cobs);
  ViewSettings v;
  v.sky_gain = 1; v.sky_texel_angle = sky_texel; v.unlit = lit_unit;
  s.p = make_params(s.b, (-dist) * c, s.fov, W, H, v);  // sets the basis, the sphere and zero motion; overwritten below
  s.p.bodies[0].obs[0] = float(s.cobs.x); s.p.bodies[0].obs[1] = float(s.cobs.y); s.p.bodies[0].obs[2] = float(s.cobs.z); s.p.bodies[0].obs[3] = float(s.Dgeo);
  set_motion(s.p, m, flags);
  return s;
}

void test_aberration_sky(gfx::Offscreen& off, const sky::Skymap& map) {
  const int W = 1280, H = 720;
  struct Case { const char* name; double eta; Vec3 bhat, look; };
  const Case cases[] = {{"eta 0.5, view 90 deg off axis", 0.5, {0, 0, 1}, {1, 0, 0}}, {"eta 0.7, view along the motion", 0.7, normalize(Vec3{0.3, 0.5, 0.8}), normalize(Vec3{0.3, 0.5, 0.8})},
                        {"eta 0.7, view against the motion", 0.7, normalize(Vec3{0.3, 0.5, 0.8}), normalize(Vec3{-0.3, -0.5, -0.8})}, {"eta 0.4, generic", 0.4, normalize(Vec3{-0.6, 0.2, 0.3}), normalize(Vec3{0.3, -0.7, 0.4})}};
  for (const Case& cs : cases) {
    ViewSettings v;
    v.sky_gain = 1.0;
    v.fov_deg = 8;
    v.sky_texel_angle = off.sky_texel_angle();
    const cam::Basis b = cam::look_at({0, 0, 0}, cs.look);
    const double fov = v.fov_deg * M_PI / 180;
    rel::Motion m{cs.bhat, cs.eta};
    gfx::SceneParams p = make_params(b, {0, 0, 0}, fov, W, H, v);
    set_motion(p, m, 1);  // aberration only
    const gfx::Shot s = off.render(p, 1.0f, W, H);
    std::mt19937 rng(8);
    int bad = 0, n = 0;
    double worst = 0, sum = 0;
    for (int k = 0; k < 4000; ++k) {
      const int x = int(rng() % W), y = int(rng() % H);
      const Vec3 dobs = cam::pixel_ray(b, x + 0.5, y + 0.5, W, H, fov);
      const Vec3 d = rel::to_rest(dobs, m);  // CPU double
      const Vec3 want = sky::sample(map, d);
      double u, vv;
      sky::dir_to_uv(d, u, vv);
      const double fx = u * map.w - 0.5, fy = vv * map.h - 0.5;
      const int ix = int(std::floor(fx)), iy = int(std::floor(fy));
      double lo = 1e30, hi = -1e30;
      for (int dy = 0; dy < 2; ++dy)
        for (int dx = 0; dx < 2; ++dx) { const double r = sky::texel(map, ix + dx, iy + dy).x; lo = std::min(lo, r); hi = std::max(hi, r); }
      const double got = s.hdr[4 * (size_t(y) * W + x)];
      const double cosdec = std::sqrt(std::max(1e-18, 1.0 - d.z * d.z));
      const double tol = (hi - lo) * (1.0 / 128.0 + 3e-7 / cosdec / (2.0 * M_PI) * map.w) + 1.5e-3 * std::abs(want.x) + 1e-6;  // float to_rest: 2x the plain sky error
      const double diff = std::abs(got - want.x);
      bad += diff > tol;
      worst = std::max(worst, diff / std::max(tol, 1e-12));
      sum += want.x;
      ++n;
    }
    report(bad == 0 && sum > 0, "aberration: sky vs CPU", "%-32s %d pixels, worst diff/tolerance %.2f, %d outside", cs.name, n, worst, bad);
  }
}

// Doppler colour: the centre of an emitting disc (T = 5772 K) against rgb_abs(D T) / rgb_abs(T) computed directly on the CPU
void test_doppler_colour(gfx::Offscreen& off) {
  const double T0 = 5772;
  const bb::RGB base = bb::rgb_abs(T0);
  struct Case { double beta; double angle_deg; };  // angle between the velocity and the (rest-frame) direction of the sphere
  const Case cases[] = {{0.3, 0}, {0.3, 120}, {0.9, 30}, {0.9, 90}, {0.9, 150}, {0.99, 60}, {0.99, 100}, {0.9999, 80}, {0.9999, 120}};
  for (const Case& cs : cases) {
    rel::Motion m{{0, 0, 1}, std::atanh(cs.beta)};
    const double a = cs.angle_deg * M_PI / 180;
    const Vec3 c{std::sin(a), 0, std::cos(a)};
    SphereScene sc = make_sphere_scene(c, 6.0, 10, m, 3, 640, 480);
    sc.p.bodies[0].phys[2] = 1.0f;  // emitting, radiance 1
    const gfx::Shot s = off.render(sc.p, 1.0f, 640, 480);
    const size_t o = 4 * (size_t(240) * 640 + 320);
    const double D = sc.Dcol;
    const bb::RGB ex = bb::rgb_abs(D * T0);
    const double want[3] = {ex.r / base.r, ex.g / base.g, ex.b / base.b};
    const double got[3] = {s.hdr[o], s.hdr[o + 1], s.hdr[o + 2]};
    double worst = 0;
    bool usable = true;
    for (int k = 0; k < 3; ++k) {
      if (want[k] < 1e-3) { usable = false; continue; }   // half-float render target: too dark to compare
      worst = std::max(worst, std::abs(got[k] / want[k] - 1));
    }
    report(usable ? worst < 0.03 : true, "Doppler colour vs Planck", "beta %.4f, %3.0f deg: D %8.4f, centre rgb (%.4g %.4g %.4g) vs (%.4g %.4g %.4g), worst %.2f%%%s", cs.beta, cs.angle_deg, D,
           got[0], got[1], got[2], want[0], want[1], want[2], 100 * worst, usable ? "" : " (too dark to compare)");
  }
}

// Penrose-Terrell: the image of a sphere stays a circle on the sphere of directions, at any speed
void test_penrose(gfx::Offscreen& off) {
  const int W = 960, H = 720;
  for (const double beta : {0.5, 0.9, 0.99}) {
    rel::Motion m{normalize(Vec3{0.2, -0.3, 1.0}), std::atanh(beta)};
    const Vec3 c = normalize(Vec3{0.8, 0.3, 0.55});
    const double dist = 4.0, alpha = std::asin(1.0 / dist);
    SphereScene sc = make_sphere_scene(c, dist, 100, m, 1, W, H);  // aberration only, unlit disc
    const gfx::Shot s = off.render(sc.p, 1.0f, W, H);
    // CPU: the image of the rest-frame cone of half-angle alpha around c, as three points -> plane (axis, offset)
    const Vec3 a = normalize(cross(c, {0, 0, 1})), bb2 = cross(c, a);
    Vec3 pts[3];
    for (int i = 0; i < 3; ++i) {
      const double ph = 2 * M_PI * i / 3.0;
      pts[i] = rel::to_observer(std::cos(alpha) * c + std::sin(alpha) * (std::cos(ph) * a + std::sin(ph) * bb2), m);
    }
    const Vec3 axis = normalize(cross(pts[1] - pts[0], pts[2] - pts[0]));
    const double ref = dot(pts[0], axis);
    // GPU: boundary pixels (inside next to outside)
    auto in = [&](int x, int y) { return s.hdr[4 * (size_t(y) * W + x)] > 0.5f; };
    const double pixel = 2 * std::tan(0.5 * sc.fov) / H;
    int count = 0;
    double worst = 0;
    for (int y = 1; y < H - 1; ++y)
      for (int x = 1; x < W - 1; ++x)
        if (in(x, y) && (!in(x - 1, y) || !in(x + 1, y) || !in(x, y - 1) || !in(x, y + 1))) {
          const Vec3 q = cam::pixel_ray(sc.b, x + 0.5, y + 0.5, W, H, sc.fov);
          worst = std::max(worst, std::abs(dot(q, axis) - ref));
          ++count;
        }
    report(count > 30 && worst < 1.5 * pixel, "Penrose-Terrell circle", "beta %.2f: %d boundary pixels, worst distance from the predicted circle %.2f px", beta, count, worst / pixel);
  }
}

// beta = 0 with every effect switched on is bit-for-bit the static render
void test_beta_zero(gfx::Offscreen& off) {
  ViewSettings v;
  v.dist = 2.4; v.fov_deg = 50; v.sky_gain = 3;
  v.sky_texel_angle = off.sky_texel_angle();
  const Vec3 pos = orbit_position(v.dist, 40, 25);
  const cam::Basis b = cam::look_at(pos, {0, 0, 0});
  gfx::SceneParams p0 = make_params(b, pos, v.fov_deg * M_PI / 180, 640, 360, v), p1 = p0;
  set_motion(p1, rel::Motion{{0, 0, 1}, 0.0}, 3);
  const gfx::Shot a = off.render(p0, 1.0f, 640, 360), c = off.render(p1, 1.0f, 640, 360);
  size_t diff = 0;
  for (size_t i = 0; i < a.hdr.size(); ++i) diff += a.hdr[i] != c.hdr[i];
  report(diff == 0, "beta = 0 is the static render", "%zu of %zu HDR values differ", diff, a.hdr.size());
}

// an unresolved body keeps its flux: sum of pixel value x pixel solid angle = radiance x pi alpha^2 / D^2
void test_point_flux(gfx::Offscreen& off) {
  const int W = 800, H = 600;
  for (const double beta : {0.0, 0.6, 0.95}) {
    rel::Motion m{{0, 0, 1}, std::atanh(std::max(beta, 1e-12))};
    if (beta == 0) m.eta = 0;
    const Vec3 c = normalize(Vec3{0.5, 0.1, 0.8});
    const double dist = 6000;  // alpha = 1.7e-4 rad: far below a pixel
    SphereScene sc = make_sphere_scene(c, dist, 40, m, 1, W, H);
    sc.p.bodies[0].phys[2] = 100.0f;  // radiance 100
    const gfx::Shot s = off.render(sc.p, 1.0f, W, H);
    const double pix = 2 * std::tan(0.5 * sc.fov) / H;
    double flux = 0;
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) {
        const double px = (x + 0.5 - 0.5 * W) * pix, py = (0.5 * H - y - 0.5) * pix;
        const double dOmega = pix * pix / std::pow(1 + px * px + py * py, 1.5);  // solid angle of a pixel of a rectilinear camera
        flux += s.hdr[4 * (size_t(y) * W + x)] * dOmega;
      }
    const double want = 100.0 * M_PI * (1.0 / dist) * (1.0 / dist) / (sc.Dgeo * sc.Dgeo);
    report(std::abs(flux / want - 1) < 0.03, "point source keeps its flux", "beta %.2f: %.5g vs %.5g (D %.3f)", beta, flux, want, sc.Dgeo);
  }
}

// Time compression must not change the physics: the same ship time gives the same observer, whatever the stepping
void test_compression_invariance() {
  auto run = [](double dt, double rate) {
    Session s;
    s.set_epoch(time::from_calendar(2026, 11, 23, 12, 0, 0));
    s.start_hop(bodies::find("jupiter"));
    while (s.mode == Mode::Align) s.tick(0.05);
    s.ship_rate = rate;
    const double target = 0.37 * s.plan.prof.total_tau();
    while (s.trip_tau < target - dt * rate) s.tick(dt);
    s.trip_tau = target;  // land exactly on the same event
    s.trip_t = s.plan.prof.coord_time(target);
    s.epoch = time::advance(s.plan.t0, s.trip_t);
    return s.observer();
  };
  const Session::Observer a = run(0.001, 40.0), b = run(0.1, 4.0);
  report(norm(a.pos - b.pos) < 1e-6 && std::abs(a.eta - b.eta) < 1e-12, "time compression leaves the physics alone", "observer position differs by %.2e m, rapidity by %.1e", norm(a.pos - b.pos), std::abs(a.eta - b.eta));
}

// Orbit lines through the whole overlay path (osculating conic, subdivision, occlusion, window clip), frame after frame as time runs at 1 day/s.
// For every body that has a line (moons of the focus, planets): (1) its label lies on a solid line within 1 px, and a visible labelled body
// without a line is a failure; (2) the solid line is the conic the integrator's own GM (scaled masses) gives, tested against an independent
// kepler::orbit_shape sampled densely; (3) what-if: the dashed line is the real orbit (reference state, real GM) hung on the N-body centre body, and
// passes through the reference position of the body. The what-if cases use Jupiter x5 and the Sun x0.9, so a wrong scale or state source shows.
double dist_to_lines(const Overlay& ov, bool dashed, double x, double y) {
  double best = 1e30;
  for (const OverlayLine& ln : ov.lines) {
    if (ln.dashed != dashed) continue;
    for (size_t k = 1; k < ln.pts.size(); ++k) {
      if (!ln.pts[k - 1].ok || !ln.pts[k].ok) continue;
      const double ax = ln.pts[k - 1].x, ay = ln.pts[k - 1].y, dx = ln.pts[k].x - ax, dy = ln.pts[k].y - ay, l2 = dx * dx + dy * dy;
      const double t = l2 > 0 ? std::clamp(((x - ax) * dx + (y - ay) * dy) / l2, 0.0, 1.0) : 0.0;
      best = std::min(best, std::hypot(x - ax - t * dx, y - ay - t * dy));
    }
  }
  return best;
}

void test_orbit_lines() {
  const int W = 1280, H = 720;
  struct Case { const char* body; bool whatif; };
  for (const Case& cs : {Case{"earth", false}, Case{"jupiter", false}, Case{"neptune", false}, Case{"earth", true}, Case{"jupiter", true}}) {
    Session s;
    s.set_epoch(time::from_calendar(2026, 11, 24, 12, 0, 0));
    s.body = bodies::find(cs.body);
    s.set_distance_radii(cs.body == std::string("neptune") ? 30.0 : 12.0);
    s.rate = 86400;
    if (cs.body == std::string("earth")) s.fov_deg = 110;  // few bodies are near the Earth in the sky: a wide field puts planets and the Moon in view more often
    if (cs.whatif) {
      s.mass_scale[size_t(bodies::find("jupiter"))] = 5.0;
      s.mass_scale[0] = 0.9;
      s.set_whatif(true);
    }
    OverlayOptions opt;
    opt.show = OrbitLines::Flags;  // the explicit flags: this test measures the lines of every body, whatever the view
    opt.planets = true;
    opt.dashes = false;  // measure the dashed line as a line
    const auto& cat = bodies::catalogue();
    double worst = 0, worst_shape = 0, worst_ref = 0;
    int checked = 0, missing = 0, shape_pts = 0, ref_pts = 0;
    for (int frame = 0; frame < 100; ++frame) {
      s.tick(1.0);
      // the camera turns by one revolution per 240 s at a fixed latitude, so 100 frames would see one side only: put it somewhere new each frame
      // (golden-angle longitudes, latitudes swinging between the poles' neighbourhoods) so every kind of view is measured
      s.cam.lon = orbitcam::wrap_lon(frame * 2.399963);
      s.cam.lat = 1.3 * std::sin(frame * 0.61);
      const Overlay ov = build_overlay(s, W, H, opt);
      const orbitcam::Pose pose = s.body_pose();
      const double fov = s.fov_deg * M_PI / 180;
      const kepler::State me = bodies::state(s.body, s.epoch);
      for (const OverlayLabel& l : ov.labels) {
        if (l.body == s.body) continue;  // the body itself is listed (a click on it is taken) but has no line to be on
        int idx = -1;
        for (int i = 0; i < int(cat.size()); ++i)
          if (l.text == display_name(cat[size_t(i)].name)) idx = i;
        if (idx < 0 || !(cat[size_t(idx)].parent == s.body || cat[size_t(idx)].parent == 0)) continue;
        if (l.x < 0 || l.y < 0 || l.x > W || l.y > H) continue;
        const double best = dist_to_lines(ov, false, l.x, l.y);
        if (best > 1e29) { ++missing; continue; }  // a visible labelled body must have its line
        worst = std::max(worst, best);
        ++checked;
      }
      // the lines themselves: independent conics, sampled densely, against the drawn lines
      auto check_conic = [&](int idx, int c, bool real) {
        const double sc_i = !real && s.whatif() ? s.mass_scale[size_t(idx)] : 1.0, sc_c = !real && s.whatif() ? s.mass_scale[size_t(c)] : 1.0;
        const kepler::State a = real ? bodies::reference_state(idx, s.epoch) : bodies::state(idx, s.epoch);
        const kepler::State pc = real ? bodies::reference_state(c, s.epoch) : bodies::state(c, s.epoch);
        kepler::OrbitShape sh = kepler::orbit_shape(a.r - pc.r, a.v - pc.v, cat[size_t(c)].gm * sc_c + cat[size_t(idx)].gm * sc_i);
        Vec3 centre = bodies::state(c, s.epoch).r - me.r;  // hung on the N-body centre, like the overlay
        Vec3 shift{0, 0, 0}, anchor_rel = a.r - pc.r;
        if (c == 0 && cat[size_t(idx)].parent == 0) {  // a planet about the Sun: the smoothed conic (system barycentre about the interior barycentre, plus the body's offset)
          const auto gm_of = [&](int j) { return cat[size_t(j)].gm * (!real && s.whatif() ? s.mass_scale[size_t(j)] : 1.0); };
          const auto st_of = [&](int j) { return real ? bodies::reference_state(j, s.epoch) : bodies::state(j, s.epoch); };
          const orbit_conic::Conic cn = orbit_conic::for_planet(idx, st_of, gm_of);
          const orbit_conic::Conic nb = orbit_conic::for_planet(idx, [&](int j) { return bodies::state(j, s.epoch); }, [&](int j) { return cat[size_t(j)].gm * (s.whatif() ? s.mass_scale[size_t(j)] : 1.0); });
          sh = cn.shape; shift = cn.shift; anchor_rel = cn.anchor;
          centre = nb.focus - me.r;
        }
        double& worst_out = real ? worst_ref : worst_shape;
        int& n = real ? ref_pts : shape_pts;
        for (int k = 0; k <= 720; ++k) {
          // k = 720 is the body itself (the reference position for the dashed line)
          const double E = k == 720 ? orbit_line::anchor_anomaly(sh, anchor_rel) : 2 * M_PI * k / 720;
          const Vec3 q = centre + shift + sh.point(E) - pose.rel;
          double px, py;
          if (!cam::project(pose.basis, q, fov, W, H, px, py) || px < 0 || py < 0 || px > W || py > H) continue;
          const cam::Hit hit = cam::ray_sphere(pose.rel, (1.0 / norm(q)) * q, s.current().radius);
          if (hit.hit && hit.t < norm(q)) continue;  // behind the focus body
          const double dd = dist_to_lines(ov, real, px, py);
          worst_out = std::max(worst_out, dd);
          ++n;
        }
      };
      for (int i = 1; i < int(cat.size()); ++i) {
        const int par = cat[size_t(i)].parent;
        if (!s.shown(i)) continue;  // v3: no line for a body that is not drawn (Io falls into Jupiter x5 and merges with it; a moon outside moons.obe)
        if (par == s.body || (par == 0 && s.body != i) || (par == 0 && i == s.body)) {
          if (par == s.body && i == s.body) continue;
          check_conic(i, par, false);
          if (s.whatif()) check_conic(i, par, true);
        }
      }
    }
    const bool ok = checked > 100 && missing == 0 && worst < 1.0 && worst_shape < 1.0 && shape_pts > 1000 && (!cs.whatif || (worst_ref < 1.0 && ref_pts > 1000));
    report(ok, "orbit lines", "%s%s: %d labels on their line (worst %.3f px), %d visible without a line, conic %.3f px over %d samples, real orbit %.3f px over %d", cs.body,
           cs.whatif ? " (what-if J x5, Sun x0.9)" : "", checked, worst, missing, worst_shape, shape_pts, worst_ref, ref_pts);
  }
}

// The whole hop through the Session state machine: align, accelerate, cruise, decelerate, arrive in orbit around the target, continuously
void test_hop_arrival() {
  Session s;
  s.set_epoch(time::from_calendar(2026, 11, 23, 12, 0, 0));
  const int from = s.body, to = bodies::find("jupiter");
  s.hop_seconds = 30;
  const double ramp_tau = 10.0;
  s.hop_beta = 0.9999;
  const bool started = s.start_hop(to);
  int frames = 0;
  while (s.mode == Mode::Align && frames++ < 100000) s.tick(1.0 / 60.0);
  const bool tripping = s.mode == Mode::Trip;
  const double clear_gap = norm(s.plan.start - bodies::position(from, s.epoch)) > 0 && !cam::ray_sphere(s.plan.start - bodies::position(from, s.epoch), s.plan.dir, s.current().radius).hit ? 1.0 : 0.0;
  const Vec3 expected_end = s.plan.start + s.plan.distance * s.plan.dir;
  const double T = s.plan.prof.total_coord_time(), ship_T = s.plan.prof.total_tau();
  const double tau_a = s.plan.prof.tau_a;
  Vec3 last_pos{};
  cam::Basis last_basis;
  double max_beta = 0;
  int guard = 0;
  while (s.mode == Mode::Trip && guard++ < 1000000) {
    const auto ob = s.observer();
    last_pos = ob.pos; last_basis = ob.basis;
    max_beta = std::max(max_beta, std::tanh(ob.eta));
    s.tick(1.0 / 60.0);
  }
  const auto after = s.observer();
  const Vec3 want_rel = s.arrival_offset;  // the sphere point facing the origin; the camera must be exactly there once in orbit
  const double pos_err = norm(after.pos - (bodies::position(to, s.epoch) + want_rel));
  const double facing = dot(normalize(want_rel), normalize(s.plan.start - bodies::position(to, s.plan.t0)));
  const double view_jump = std::acos(std::min(1.0, dot(after.basis.fwd, last_basis.fwd)));
  report(started && tripping && s.mode == Mode::Orbit && s.body == to && pos_err < 1.0 && view_jump < 0.05 && clear_gap == 1.0 && facing > 0.999 && max_beta > 0.9998 && std::abs(time::diff(s.epoch, s.plan.t0) - T) < 0.1 && tau_a == ramp_tau,
         "hop: Earth -> Jupiter, continuous arrival", "rest frame %.1f s, ship %.1f s (ramps %.0f s), max beta %.6f, arrival position error %.3f m, view jump on arrival %.4f rad, frames %d, end point off by %.2e m, departure track clears the origin %s, arrival faces the origin (cos %.6f)", T, ship_T, tau_a,
         max_beta, pos_err, view_jump, guard, norm(last_pos - expected_end), clear_gap == 1.0 ? "yes" : "NO", facing);
  (void)from;
}

// ---- rings and eclipses: GPU against the same models on the CPU (double) ---------------------------------------------------------------------
gfx::SceneParams scene_base(const cam::Basis& b, double fov, int W, int H) {
  gfx::SceneParams p{};
  auto put = [](float* d, Vec3 x, double w = 0) { d[0] = float(x.x); d[1] = float(x.y); d[2] = float(x.z); d[3] = float(w); };
  for (auto& r : p.rings) r.pole[3] = -1.0f;
  p.gain[0] = 1.0f;
  put(p.fwd, b.fwd); put(p.right, b.right); put(p.up, b.up);
  p.view[0] = float(std::tan(0.5 * fov)); p.view[1] = float(W); p.view[2] = float(H);
  p.skyp[0] = 1; p.skyp[1] = 0; p.skyp[2] = 0;
  put(p.motion, {0, 0, 1}, 0);
  p.motion2[0] = 1; p.motion2[1] = 1; p.motion2[2] = 0; p.motion2[3] = 1;
  return p;
}

void test_rings_gpu(gfx::Offscreen& off) {
  const double R = 58232e3;
  struct Case { const char* name; Vec3 cam_dir; Vec3 sun; Vec3 pole; };
  const Case cases[] = {{"face-on, sun overhead", {0, 0, 1}, {0, 0, 1}, {0, 0, 1}},
                        {"oblique, sunlit side, planet shadow", normalize(Vec3{0.8, 0.1, 0.45}), normalize(Vec3{-0.9, 0.2, 0.25}), {0, 0, 1}},
                        {"unlit side (light through the rings)", normalize(Vec3{0.7, -0.3, 0.5}), normalize(Vec3{0.2, 0.5, -0.6}), {0, 0, 1}}};
  const int W = 1280, H = 720;
  for (const Case& cs : cases) {
    const double D = 7.0 * R, fov = 50 * M_PI / 180;
    const Vec3 pos = D * cs.cam_dir;
    const cam::Basis b = cam::look_at(pos, {0, 0, 0}, std::abs(cs.cam_dir.z) > 0.99 ? Vec3{0, 1, 0} : Vec3{0, 0, 1});
    gfx::SceneParams p = scene_base(b, fov, W, H);
    const Vec3 c = (-1.0 / D) * pos;
    auto put = [](float* d, Vec3 x, double w = 0) { d[0] = float(x.x); d[1] = float(x.y); d[2] = float(x.z); d[3] = float(w); };
    put(p.bodies[0].dir, c, D);
    p.bodies[0].phys[0] = float(R); p.bodies[0].phys[1] = 0.0f; p.bodies[0].phys[2] = 0.0f; p.bodies[0].phys[3] = 5772.0f;  // a black planet: only the rings and the shadow show
    put(p.bodies[0].sun, cs.sun, 1.0);
    put(p.bodies[0].obs, c, 1.0);
    p.extra[0] = 1;
    p.rings[0].pole[0] = float(cs.pole.x); p.rings[0].pole[1] = float(cs.pole.y); p.rings[0].pole[2] = float(cs.pole.z); p.rings[0].pole[3] = 0;
    p.rings[0].misc[0] = 0; p.rings[0].misc[1] = float(rings::kSystems[0].omega); p.rings[0].misc[2] = float(rings::kSystems[0].inner_km); p.rings[0].misc[3] = float(rings::kSystems[0].outer_km);
    const gfx::Shot s = off.render(p, 1.0f, W, H);
    std::mt19937 rng(21);
    int bad = 0, n = 0, bright = 0, shadowed = 0, skipped = 0;
    double worst = 0;
    const double alpha_s = std::asin(6.957e8 / 1.495978707e11);
    const double pixel = 2 * std::tan(0.5 * fov) / H;
    for (int k = 0; k < 30000; ++k) {
      const int x = int(rng() % W), y = int(rng() % H);
      const Vec3 d = cam::pixel_ray(b, x + 0.5, y + 0.5, W, H, fov);
      if (cam::ray_sphere(pos, d, R).hit) continue;  // the planet is black: nothing to compare
      if (std::abs(norm(cross(pos, d)) / R - 1.0) < 4e-3) { ++skipped; continue; }  // the limb: hit or miss is decided by float rounding
      const double den = dot(d, cs.pole);
      if (std::abs(den) < 1e-6) continue;
      const double t = -dot(pos, cs.pole) / den;
      double want = 0;
      if (t > 0) {
        const Vec3 hit = pos + t * d;
        const double rkm = norm(hit) / 1e3;
        const double dr = 1.5 * pixel * t / std::max(std::abs(den), 0.05) / 1e3;  // radial size of ~1.5 pixels, km
        if (rkm >= rings::kSystems[0].inner_km && rkm <= rings::kSystems[0].outer_km) {
          const double tau = rings::tau(0, rkm);
          if (std::abs(rings::tau(0, rkm - dr) - tau) > 1e-9 || std::abs(rings::tau(0, rkm + dr) - tau) > 1e-9) { ++skipped; continue; }  // next to an edge or the ripple
          if (tau > 0) {
            const double mu_v = std::abs(den), mu_s = std::abs(dot(cs.sun, cs.pole));
            const bool same = (dot(pos, cs.pole) >= 0) == (dot(cs.sun, cs.pole) >= 0);
            want = rings::radiance(rings::kSystems[0].omega, 1.0, tau, mu_s, mu_v, same) * eclipse::sun_visibility(hit, cs.sun, alpha_s, {0, 0, 0}, R);
            if (eclipse::sun_visibility(hit, cs.sun, alpha_s, {0, 0, 0}, R) < 0.5) ++shadowed;
          }
        }
      }
      const double got = s.hdr[4 * (size_t(y) * W + x)];
      double slack = 0.03;
      if (t > 0) {  // in the penumbra of the planet the radiance changes by 100 % within a few pixels: allow the float rounding of the angular overlap
        const double v = eclipse::sun_visibility(pos + t * d, cs.sun, alpha_s, {0, 0, 0}, R);
        if (v > 0.01 && v < 0.99) slack = 0.30;
      }
      worst = std::max(worst, std::abs(got - want) / std::max(want, 1e-3));
      if (std::abs(got - want) > slack * want + 2e-4 && bad < 6) {
        const double den2 = dot(d, cs.pole), t2 = -dot(pos, cs.pole) / den2;
        const Vec3 hit2 = pos + t2 * d;
        std::fprintf(stderr, "  [rings %s] bad pixel (%d,%d): gpu %.5f cpu %.5f; r %.1f km, tau %.3f, vis %.3f, planet miss %.4f R\n", cs.name, x, y, got, want, norm(hit2) / 1e3, rings::tau(0, norm(hit2) / 1e3),
                     eclipse::sun_visibility(hit2, cs.sun, alpha_s, {0, 0, 0}, R), norm(cross(pos, d)) / R);
      }
      bad += std::abs(got - want) > slack * want + 2e-4;
      bright += want > 0.05;
      ++n;
    }
    report(bad == 0 && bright > 300, "rings GPU vs CPU model", "%-38s %d pixels (%d bright, %d in the planet's shadow, %d near edges skipped), worst relative %.3f, %d bad", cs.name, n, bright, shadowed, skipped, worst, bad);
  }
}

void test_eclipse_gpu(gfx::Offscreen& off) {
  const double Re = 6.371e6, Rm = 1.7374e6, Dm = 3.55e8;  // inside the umbra length (3.73e8 m): a total eclipse, umbra radius ~ 90 km
  const int W = 1280, H = 720;
  const double fov = 30 * M_PI / 180, D = 3 * Re;
  const Vec3 pos{D, 0, 0};
  const cam::Basis b = cam::look_at(pos, {0, 0, 0}, {0, 0, 1});
  const Vec3 sun = normalize(Vec3{0.8, 0.45, 0.3}), n0 = normalize(Vec3{0.9, 0.25, 0.2});
  const Vec3 moon = Re * n0 + Dm * sun;                    // the shadow axis passes through the surface point n0
  gfx::SceneParams p = scene_base(b, fov, W, H);
  auto put = [](float* d, Vec3 x, double w = 0) { d[0] = float(x.x); d[1] = float(x.y); d[2] = float(x.z); d[3] = float(w); };
  const Vec3 c{-1, 0, 0};
  put(p.bodies[0].dir, c, D);
  p.bodies[0].phys[0] = float(Re); p.bodies[0].phys[1] = 0.5f; p.bodies[0].phys[2] = 0.0f; p.bodies[0].phys[3] = 5772.0f;
  put(p.bodies[0].sun, sun, 1.0);
  put(p.bodies[0].obs, c, 1.0);
  put(p.bodies[0].occ[0], moon, Rm);
  p.extra[0] = 1;
  const gfx::Shot s = off.render(p, 1.0f, W, H);
  const double alpha_s = std::asin(6.957e8 / 1.495978707e11);
  std::mt19937 rng(5);
  int bad = 0, n = 0, dark = 0, partial = 0;
  double worst = 0;
  for (int k = 0; k < 60000; ++k) {
    const int x = int(rng() % W), y = int(rng() % H);
    const Vec3 d = cam::pixel_ray(b, x + 0.5, y + 0.5, W, H, fov);
    const cam::Hit h = cam::ray_sphere(pos, d, Re);
    if (!h.hit) continue;
    const Vec3 P = pos + h.t * d;
    const Vec3 nrm = (1.0 / Re) * P;
    const double vis = eclipse::sun_visibility(P, sun, alpha_s, moon, Rm);
    const double want = 0.5 * std::max(dot(nrm, sun), 0.0) * vis;
    const double got = s.hdr[4 * (size_t(y) * W + x)];
    worst = std::max(worst, std::abs(got - want));
    bad += std::abs(got - want) > 0.01 * want + 2e-4;
    dark += vis < 0.01 && dot(nrm, sun) > 0.3;
    partial += vis > 0.05 && vis < 0.95;
    ++n;
  }
  report(bad == 0 && dark > 20 && partial > 20, "eclipse shadow GPU vs CPU", "%d pixels on the planet (%d in the umbra, %d in the penumbra), worst |diff| %.2e, %d bad", n, dark, partial, worst, bad);
}

// ---- atmosphere, HDR10, bloom, limb darkening ---------------------------------------------------------------------------------------------------
void test_atmosphere_gpu(gfx::Offscreen& off) {
  const double R = bodies::catalogue()[size_t(bodies::find("earth"))].radius, D = 4.0 * R, fov = 40 * M_PI / 180;  // the radius the renderer's LUTs are built for
  const int W = 1280, H = 720;
  const Vec3 pos{D, 0, 0};
  const cam::Basis b = cam::look_at(pos, {0, 0, 0}, {0, 0, 1});
  const Vec3 sun = normalize(Vec3{0.7, 0.5, 0.3});
  const atmosphere::Params ap = atmosphere::for_body("earth");
  gfx::SceneParams p = scene_base(b, fov, W, H);
  auto put = [](float* d, Vec3 x, double w = 0) { d[0] = float(x.x); d[1] = float(x.y); d[2] = float(x.z); d[3] = float(w); };
  const Vec3 c{-1, 0, 0};
  put(p.bodies[0].dir, c, D);
  p.bodies[0].phys[0] = float(R); p.bodies[0].phys[1] = 0.3f; p.bodies[0].phys[2] = 0.0f; p.bodies[0].phys[3] = 5772.0f;
  put(p.bodies[0].sun, sun, 1.0);
  put(p.bodies[0].obs, c, 1.0);
  p.bodies[0].atm0[0] = float(ap.H_rayleigh); p.bodies[0].atm0[1] = float(ap.H_mie); p.bodies[0].atm0[2] = float(ap.top); p.bodies[0].atm0[3] = float(ap.g);
  put(p.bodies[0].atm1, ap.beta_rayleigh); put(p.bodies[0].atm2, ap.beta_mie); put(p.bodies[0].atm3, ap.beta_abs);
  put(p.bodies[0].atm4, ap.beta_ozone, 1 + atmosphere::lut_layer("earth"));
  const atmosphere::Luts L = atmosphere::make_luts(ap, R);
  const gfx::Shot s = off.render(p, 1.0f, W, H);
  std::mt19937 rng(17);
  int bad = 0, n = 0, glow = 0;
  double worst = 0;
  for (int k = 0; k < 40000; ++k) {
    const int x = int(rng() % W), y = int(rng() % H);
    const Vec3 d = cam::pixel_ray(b, x + 0.5, y + 0.5, W, H, fov);
    const double bb = dot(pos, d);
    const Vec3 hv = pos - bb * d;
    const double Ra = R + ap.top, disc = Ra * Ra - dot(hv, hv);
    if (disc <= 0) continue;
    const double sq = std::sqrt(disc);
    double t0 = std::max(-bb - sq, 0.0), t1 = -bb + sq;
    const cam::Hit hit = cam::ray_sphere(pos, d, R);
    Vec3 surf{0, 0, 0};
    if (hit.hit) {  // a grey Lambert surface lit through the atmosphere
      t1 = std::min(t1, hit.t);
      const Vec3 nrm = (1.0 / R) * (pos + hit.t * d);
      const double v = 0.3 * std::max(dot(nrm, sun), 0.0);
      const Vec3 ts = atmosphere::lut_transmittance(L, R, dot(nrm, sun));
      surf = {v * ts.x, v * ts.y, v * ts.z};
    }
    const atmosphere::Result r = atmosphere::integrate_lut(ap, L, pos, d, t0, t1, sun, 1.0, 16, true, hit.hit);
    const Vec3 want{surf.x * r.transmittance.x + r.inscatter.x, surf.y * r.transmittance.y + r.inscatter.y, surf.z * r.transmittance.z + r.inscatter.z};
    const size_t o = 4 * (size_t(y) * W + x);
    const double got[3] = {s.hdr[o], s.hdr[o + 1], s.hdr[o + 2]}, w3[3] = {want.x, want.y, want.z};
    double rel = 0;
    bool ok = true;
    for (int q = 0; q < 3; ++q) { rel = std::max(rel, std::abs(got[q] - w3[q]) / std::max(w3[q], 1e-3)); ok = ok && std::abs(got[q] - w3[q]) <= 0.03 * w3[q] + 3e-4; }
    worst = std::max(worst, rel);
    bad += !ok;
    glow += (!hit.hit && want.z > 0.01);
    ++n;
  }
  report(bad == 0 && glow > 40, "atmosphere GPU vs CPU", "Earth, %d pixels (%d in the limb glow), worst relative %.3f, %d bad", n, glow, worst, bad);
}

// The height of the atmosphere, found in the GPU image: above ~45 km the limb is optically thin (red grazing optical depth < 0.02, the ozone layer
// ends at 40 km, aerosols are gone), so its radiance falls as the density along the tangent ray: L ~ exp(-h / H) sqrt(R + h), an e-folding height
// of H (1 + H / 2R) = 8.005 km for the 8 km Rayleigh scale height. Earth from 2 R, sun behind the camera, ~0.5 km per pixel at the limb; the
// e-folding height is fitted to the red channel between 45 and 75 km tangent height. A wrong metres-to-radii conversion, top or scale height moves it.
void test_limb_height_gpu(gfx::Offscreen& off) {
  const double R = bodies::catalogue()[size_t(bodies::find("earth"))].radius, D = 2.0 * R;
  const int W = 64, H = 720;
  const double fov = 2.0 * std::atan(0.5 * H * 0.5e3 / std::sqrt(D * D - R * R));  // 0.5 km per pixel at the limb distance
  const Vec3 pos{D, 0, 0}, sun{1, 0, 0};
  const Vec3 tan_top{R * R / D, 0, R * std::sqrt(1 - R * R / (D * D))};  // the limb point straight "up" from the camera's view of the centre
  const Vec3 aim = tan_top + (60e3) * normalize(tan_top);                 // frame centred at about 60 km tangent height
  const cam::Basis b = cam::look_at(pos, aim, {0, 0, 1});  // image rows run along the local vertical at the limb
  const atmosphere::Params ap = atmosphere::for_body("earth");
  gfx::SceneParams p = scene_base(b, fov, W, H);
  auto put = [](float* d, Vec3 x, double w = 0) { d[0] = float(x.x); d[1] = float(x.y); d[2] = float(x.z); d[3] = float(w); };
  const Vec3 c{-1, 0, 0};
  put(p.bodies[0].dir, c, D);
  p.bodies[0].phys[0] = float(R); p.bodies[0].phys[1] = 0.3f; p.bodies[0].phys[2] = 0.0f; p.bodies[0].phys[3] = 5772.0f;
  put(p.bodies[0].sun, sun, 1.0);
  put(p.bodies[0].obs, c, 1.0);
  p.bodies[0].atm0[0] = float(ap.H_rayleigh); p.bodies[0].atm0[1] = float(ap.H_mie); p.bodies[0].atm0[2] = float(ap.top); p.bodies[0].atm0[3] = float(ap.g);
  put(p.bodies[0].atm1, ap.beta_rayleigh); put(p.bodies[0].atm2, ap.beta_mie); put(p.bodies[0].atm3, ap.beta_abs);
  put(p.bodies[0].atm4, ap.beta_ozone, 1 + atmosphere::lut_layer("earth"));
  const gfx::Shot s = off.render(p, 1.0f, W, H);
  double sx = 0, sy = 0, sxx = 0, sxy = 0;
  int n = 0;
  double h_top = -1, h_min = 1e9, h_max = -1e9, peak_b = 0, fit_lo = 1e9, fit_hi = -1e9;
  for (int y = 0; y < H; ++y) {
    const Vec3 d = cam::pixel_ray(b, W / 2 + 0.5, y + 0.5, W, H, fov);
    if (cam::ray_sphere(pos, d, R).hit) continue;
    const double h = norm(cross(pos, d)) - R;  // tangent height of the ray
    const float* px = &s.hdr[4 * (size_t(y) * W + W / 2)];
    h_min = std::min(h_min, h); h_max = std::max(h_max, h);
    peak_b = std::max(peak_b, double(px[2]));
    if (h < 45e3 || h > 75e3 || px[0] <= 0) continue;
    fit_lo = std::min(fit_lo, h); fit_hi = std::max(fit_hi, h);
    const double lx = h / 1e3, ly = std::log(double(px[0]));
    sx += lx; sy += ly; sxx += lx * lx; sxy += lx * ly; ++n;
  }
  for (int y = 0; y < H; ++y) {  // the highest tangent height where the blue limb is still at 1 % of its brightest
    const Vec3 d = cam::pixel_ray(b, W / 2 + 0.5, y + 0.5, W, H, fov);
    if (cam::ray_sphere(pos, d, R).hit) continue;
    if (s.hdr[4 * (size_t(y) * W + W / 2) + 2] >= 0.01 * peak_b) h_top = std::max(h_top, norm(cross(pos, d)) - R);
  }
  const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx), He = -1.0 / slope;
  // the fit must span the band (a frame turned the wrong way once gave rows 2 km apart and a meaningless pass)
  report(n > 40 && fit_lo < 46e3 && fit_hi > 74e3 && std::abs(He - 8.005) < 0.03 * 8.005, "limb height (e-fold vs scale height)",
         "e-folding height %.3f km from %d rows at 45-75 km (expected 8.005 = 8 km Rayleigh scale height); frame %.0f..%.0f km; blue at 1 %% of its peak up to %.0f km", He, n,
         h_min / 1e3, h_max / 1e3, h_top / 1e3);
}

// Riding along with the ISS (block 4): the camera at the SGP4 position, the frame radial / along-track / orbit normal, free look without roll.
// Oracle: seen from a height h above a sphere of radius R the horizon lies acos(R / (R + h)) below the horizontal (about 20.6 deg at 420 km).
// With the camera level (pitch 0) and looking along d = fwd + a right + b up, the horizon is where b = -tan(dip) sqrt(1 + a^2): the solid limb
// (no atmosphere, no sky) is found in three columns of the GPU image and must sit within 1 px of that row; the two side columns at +-a must agree,
// which a rolled camera would not do. Also: the eye is at the satellite (within 1 m), and the wheel neither zooms nor ends the ride.
void test_ride_along_gpu(gfx::Offscreen& off) {
  const int iss = satellites::find("iss"), earth = bodies::find("earth");
  if (iss < 0 || earth < 0 || !satellites::active()) { report(false, "ride along (ISS horizon)", "no ISS or no Earth"); return; }
  Session s;
  s.body = earth;
  time::Epoch t = time::from_calendar(2026, 12, 19, 12, 0, 0);
  kepler::State st;
  auto sunlit = [&](const time::Epoch& e) {  // the ISS in sunlight and the Sun at least 30 deg above its horizontal
    if (!satellites::active()->state_barycentric(iss, e, st)) return false;
    const Vec3 r = normalize(st.r - bodies::position(earth, e)), sun = normalize(bodies::position(0, e) - st.r);
    return dot(r, sun) > 0.5;
  };
  int tries = 0;
  while (!sunlit(t) && tries++ < 200) t = time::advance(t, 60.0);
  s.set_epoch(t);
  s.atmospheres = false;
  s.sky_gain = 0;
  s.fov_deg = 60;
  s.start_ride(iss);
  if (!s.riding()) { report(false, "ride along (ISS horizon)", "start_ride did not start the ride"); return; }
  const Vec3 ep = bodies::position(earth, s.epoch);
  satellites::active()->state_barycentric(iss, s.epoch, st);
  const double eye_err = norm(s.camera_position() - st.r);
  const double R = bodies::catalogue()[size_t(earth)].radius, rr = norm(st.r - ep), dip = std::acos(R / rr);
  // face the Sun's azimuth, level: the horizon ahead is in daylight
  const orbitcam::Frame f = s.body_frame();
  const Vec3 up = normalize(st.r - ep), sun = normalize(bodies::position(0, s.epoch) - st.r);
  const Vec3 sun_h = normalize(sun - dot(sun, up) * up);
  s.cam.yaw = std::atan2(dot(sun_h, cross(up, f.y)), dot(sun_h, f.y));  // +yaw turns left: from along-track (f.y) towards up x f.y
  s.cam.pitch = 0;
  const double wheel_d = s.cam.distance;
  s.wheel(3);
  const bool wheel_ok = s.riding() && s.cam.distance == wheel_d;
  const int W = 640, H = 720;
  const Scene sc = s.scene(W, H);
  const gfx::Shot shot = off.render(sc.params, sc.exposure, W, H);
  const orbitcam::Pose ps = s.pose();
  const double roll = std::asin(std::clamp(dot(ps.basis.right, up), -1.0, 1.0));  // a level camera has its right axis in the horizontal
  const double tv = std::tan(0.5 * s.fov_deg * M_PI / 180), aspect = double(W) / H;
  auto found = [&](int x) {  // first row from the top that is lit ground (FragCoord of its top edge)
    for (int y = 0; y < H; ++y) {
      const float* q = &shot.hdr[4 * (size_t(y) * W + size_t(x))];
      if (q[0] + q[1] + q[2] > 1e-3f) return double(y);
    }
    return -1.0;
  };
  auto expected = [&](int x) {  // FragCoord y of the horizon in column x (pixel centre at x + 0.5)
    const double a = ((x + 0.5) / W * 2 - 1) * tv * aspect;
    const double ndc_y = -std::tan(dip) * std::sqrt(1 + a * a) / tv;
    return 0.5 * H * (1 - ndc_y);
  };
  double worst = 0;
  const int cols[3] = {W / 8, W / 2, W - 1 - W / 8};
  double got[3];
  for (int k = 0; k < 3; ++k) {
    got[k] = found(cols[k]);
    worst = std::max(worst, got[k] < 0 ? 1e9 : std::abs(got[k] - expected(cols[k])));
  }
  const double asym = std::abs(got[0] - got[2]);
  report(eye_err < 1.0 && worst <= 1.0 && asym <= 1.0 && std::abs(roll) < 1e-9 && wheel_ok, "ride along (ISS horizon)",
         "height %.1f km, dip %.3f deg: horizon rows %.0f / %.0f / %.0f, expected %.1f / %.1f / %.1f (worst %.2f px); sides differ by %.0f px; roll %.1e rad; "
         "eye %.3f m from the ISS; wheel %s",
         (rr - R) / 1000, dip * 180 / M_PI, got[0], got[1], got[2], expected(cols[0]), expected(cols[1]), expected(cols[2]), worst, asym, roll, eye_err,
         wheel_ok ? "ignored" : "CHANGED THE RIDE");
  s.select_sat(iss);  // a new selection ends the ride
  report(!s.riding(), "ride along ends on a new selection", "%s", s.riding() ? "still riding" : "back to orbiting the ISS");
}

// Titan's colour on the GPU: the disc at full phase, summed over the image, is the geometric albedo; it must match the CPU's (atmosphere::
// geometric_albedo, which core tests hold to Karkoschka 1994: 0.2735 / 0.2198 / 0.1295) within 3 %. Mutation: the haze without absorption, with
// its own LUTs, must be grey (R/B under 1.5), so the check cannot pass on a grey disc.
void test_titan_colour_gpu(gfx::Offscreen& off) {
  const double R = bodies::catalogue()[size_t(bodies::find("titan"))].radius, D = 200.0 * R;
  const int W = 400, H = 400;
  const atmosphere::Params real = atmosphere::for_body("titan");
  const double Rt = R + real.top, fov = 2.0 * std::atan(1.25 * Rt / D);
  const Vec3 pos{D, 0, 0}, sun{1, 0, 0};  // the Sun behind the camera: full phase
  const cam::Basis b = cam::look_at(pos, {0, 0, 0}, {0, 0, 1});
  auto disc = [&](const atmosphere::Params& ap, double out[3]) {
    off.set_atmosphere(atmosphere::lut_layer("titan"), ap, R);
    gfx::SceneParams p = scene_base(b, fov, W, H);
    auto put = [](float* d, Vec3 x, double w = 0) { d[0] = float(x.x); d[1] = float(x.y); d[2] = float(x.z); d[3] = float(w); };
    const Vec3 c{-1, 0, 0};
    put(p.bodies[0].dir, c, D);
    p.bodies[0].phys[0] = float(R); p.bodies[0].phys[1] = 0.27f; p.bodies[0].phys[2] = 0.0f; p.bodies[0].phys[3] = 5772.0f;
    put(p.bodies[0].sun, sun, 1.0); put(p.bodies[0].obs, c, 1.0);
    p.bodies[0].atm0[0] = float(ap.H_rayleigh); p.bodies[0].atm0[1] = float(ap.H_mie); p.bodies[0].atm0[2] = float(ap.top); p.bodies[0].atm0[3] = float(ap.g);
    put(p.bodies[0].atm1, ap.beta_rayleigh); put(p.bodies[0].atm2, ap.beta_mie); put(p.bodies[0].atm3, ap.beta_abs);
    put(p.bodies[0].atm4, ap.beta_ozone, 1 + atmosphere::lut_layer("titan"));
    const gfx::Shot s = off.render(p, 1.0f, W, H);
    const double pix = 2.0 * std::tan(fov / 2) / H;  // radians per pixel (narrow field: solid angle pix^2)
    double sum[3] = {0, 0, 0};
    for (size_t i = 0; i < size_t(W) * H; ++i)
      for (int q = 0; q < 3; ++q) sum[q] += s.hdr[4 * i + size_t(q)];
    const double disc_sr = M_PI * (R / D) * (R / D);
    for (int q = 0; q < 3; ++q) out[q] = sum[q] * pix * pix / disc_sr;
  };
  atmosphere::Params grey = real;
  grey.beta_abs = {0, 0, 0};
  double g[3], a[3];
  disc(grey, g);
  disc(real, a);  // last: leaves the real Titan LUTs in place
  const Vec3 want = atmosphere::geometric_albedo(real, atmosphere::make_luts(real, R), 0.27);
  const double w3[3] = {want.x, want.y, want.z};
  double worst = 0;
  for (int q = 0; q < 3; ++q) worst = std::max(worst, std::abs(a[q] - w3[q]) / w3[q]);
  report(worst < 0.03 && g[0] / g[2] < 1.5, "titan colour (geometric albedo)", "GPU %.4f %.4f %.4f vs CPU %.4f %.4f %.4f (worst %.1f %%; Karkoschka 0.2735 0.2198 0.1295); without absorption R/B %.2f",
         a[0], a[1], a[2], w3[0], w3[1], w3[2], 100 * worst, g[0] / g[2]);
}

void test_hdr10_gpu(gfx::Offscreen& off) {
  const int W = 320, H = 240;
  for (const double radiance : {0.02, 0.3, 1.0, 5.0, 40.0}) {
    const cam::Basis b = cam::look_at({0, 0, 0}, {1, 0, 0}, {0, 0, 1});
    gfx::SceneParams p = scene_base(b, 5 * M_PI / 180, W, H);
    auto put = [](float* d, Vec3 x, double w = 0) { d[0] = float(x.x); d[1] = float(x.y); d[2] = float(x.z); d[3] = float(w); };
    put(p.bodies[0].dir, {1, 0, 0}, 3.0);
    p.bodies[0].phys[0] = 1.0f; p.bodies[0].phys[2] = float(radiance); p.bodies[0].phys[3] = 5772.0f;
    put(p.bodies[0].sun, {1, 0, 0}, 1.0);
    put(p.bodies[0].obs, {1, 0, 0}, 1.0);
    gfx::PostParams post;
    post.exposure = 1.0f; post.mode = 1.0f;
    off.set_hdr10(true);
    const gfx::Shot s = off.render(p, post, W, H);
    off.set_hdr10(false);
    const size_t o = 4 * (size_t(H / 2) * W + W / 2);
    const Vec3 want = hdr10::encode({radiance, radiance, radiance});
    const double got[3] = {s.ldr16[o] / 65535.0, s.ldr16[o + 1] / 65535.0, s.ldr16[o + 2] / 65535.0};
    const double w3[3] = {want.x, want.y, want.z};
    double worst = 0;
    for (int k = 0; k < 3; ++k) worst = std::max(worst, std::abs(got[k] - w3[k]));
    report(worst < 1.5e-3, "HDR10 (PQ, BT.2020) vs CPU", "radiance %6.2f: code (%.4f %.4f %.4f) vs (%.4f %.4f %.4f), worst %.1e", radiance, got[0], got[1], got[2], w3[0], w3[1], w3[2], worst);
  }
}

// The HDR window (tone-map mode 2 into the A2B10G10R10 / HDR10_ST2084 swapchain format): scene radiance below and inside the shoulder, with and without
// a UI image composited (opaque, half-covered, coloured), against hdr10::window_encode on the CPU, code value by code value (10 bits).
void test_hdr_window_gpu(gfx::Offscreen& off) {
  const int W = 320, H = 240;
  const double paper = 203, peak = 1000, ui_white = 180;
  std::vector<uint8_t> ui(size_t(W) * H * 4, 0);
  struct Block { int x0, x1; hdr10::Ui px; const char* name; };
  const Block blocks[] = {{150, 160, {255, 255, 255, 255}, "opaque white"}, {160, 170, {64, 64, 64, 128}, "half grey"}, {170, 180, {200, 30, 30, 230}, "red 90 %"}};
  for (const Block& b : blocks)
    for (int y = 100; y < 140; ++y)
      for (int x = b.x0; x < b.x1; ++x) {
        uint8_t* q = &ui[4 * (size_t(y) * W + x)];
        q[0] = b.px.r; q[1] = b.px.g; q[2] = b.px.b; q[3] = b.px.a;
      }
  int worst = 0, checked = 0;
  std::string detail;
  for (const bool with_ui : {false, true}) {
    off.set_ui(with_ui ? ui : std::vector<uint8_t>{}, W, H);
    for (const double radiance : {0.02, 0.3, 1.0, 5.0, 40.0}) {  // 4 and 61 nits ... 1015 and 8120 nits: the last two inside the shoulder (knee 750)
      const cam::Basis b = cam::look_at({0, 0, 0}, {1, 0, 0}, {0, 0, 1});
      gfx::SceneParams p = scene_base(b, 5 * M_PI / 180, W, H);
      auto put = [](float* d, Vec3 x, double w = 0) { d[0] = float(x.x); d[1] = float(x.y); d[2] = float(x.z); d[3] = float(w); };
      put(p.bodies[0].dir, {1, 0, 0}, 3.0);
      p.bodies[0].phys[0] = 1.0f; p.bodies[0].phys[2] = float(radiance); p.bodies[0].phys[3] = 5772.0f;
      put(p.bodies[0].sun, {1, 0, 0}, 1.0);
      put(p.bodies[0].obs, {1, 0, 0}, 1.0);
      gfx::PostParams post;
      post.mode = 2.0f; post.paper_white = float(paper); post.peak = float(peak); post.ui_white = float(ui_white);
      const gfx::Shot s = off.render(p, post, W, H);
      auto check_px = [&](int x, int y, hdr10::Ui u, const char* what) {
        const uint32_t v = s.ldr10[size_t(y) * W + x];
        const double lin = s.hdr[4 * (size_t(y) * W + x)];  // the scene value the tone-map read (the disc is uniform: emissive, no limb darkening)
        const Vec3 want = hdr10::window_encode({lin, lin, lin}, paper, peak, with_ui ? u : hdr10::Ui{}, ui_white);
        const int got[3] = {int(v & 1023u), int((v >> 10) & 1023u), int((v >> 20) & 1023u)};
        const double w3[3] = {want.x, want.y, want.z};
        for (int k = 0; k < 3; ++k) {
          const int d = std::abs(got[k] - int(std::lround(1023.0 * w3[k])));
          if (d > worst) { worst = d; detail = std::string(what) + " at radiance " + std::to_string(radiance); }
        }
        ++checked;
      };
      check_px(W / 2 - 20, H / 2, {}, "scene");
      for (const Block& bl : blocks) check_px((bl.x0 + bl.x1) / 2, 120, bl.px, bl.name);
    }
  }
  off.set_ui({}, W, H);
  report(worst <= 1 && checked == 40, "HDR window (PQ, shoulder, UI) vs CPU", "%d pixels: radiance 0.02 .. 40 (inside the shoulder above 3.7), opaque / half / coloured UI, worst %d of 1023 codes%s%s", checked, worst,
         worst ? " at " : "", worst ? detail.c_str() : "");
}

void test_bloom_gpu(gfx::Offscreen& off) {
  const int W = 512, H = 512;
  auto make = [&](double fov_deg, double dist, double radiance) {
    const cam::Basis b = cam::look_at({0, 0, 0}, {1, 0, 0}, {0, 0, 1});
    gfx::SceneParams p = scene_base(b, fov_deg * M_PI / 180, W, H);
    auto put = [](float* d, Vec3 x, double w = 0) { d[0] = float(x.x); d[1] = float(x.y); d[2] = float(x.z); d[3] = float(w); };
    put(p.bodies[0].dir, {1, 0, 0}, dist);
    p.bodies[0].phys[0] = 1.0f; p.bodies[0].phys[2] = float(radiance); p.bodies[0].phys[3] = 5772.0f;
    put(p.bodies[0].sun, {1, 0, 0}, 1.0);
    put(p.bodies[0].obs, {1, 0, 0}, 1.0);
    return p;
  };
  // uniform field: blur(uniform) = uniform, so bloom changes nothing
  const gfx::SceneParams uni = make(4, 1.5, 0.4);
  off.set_bloom(0.0f); const gfx::Shot a = off.render(uni, 1.0f, W, H);
  off.set_bloom(1.0f); const gfx::Shot c = off.render(uni, 1.0f, W, H);
  int diff = 0;
  for (size_t i = 0; i < a.ldr.size(); i += 4) diff += std::abs(int(a.ldr[i + 1]) - int(c.ldr[i + 1])) > 1;
  report(diff == 0, "bloom leaves a uniform field alone", "%d of %d pixels differ by more than 1 level", diff, W * H);
  // a small bright disc: the centre loses, the surroundings gain
  const gfx::SceneParams spot = make(40, 40, 30.0);
  off.set_bloom(0.0f); const gfx::Shot s0 = off.render(spot, 1.0f, W, H);
  off.set_bloom(0.6f); const gfx::Shot s1 = off.render(spot, 1.0f, W, H);
  off.set_bloom(0.0f);
  auto g = [&](const gfx::Shot& s, int x, int y) { return int(s.ldr[4 * (size_t(y) * W + x) + 1]); };
  report(g(s1, W / 2, H / 2) <= g(s0, W / 2, H / 2) && g(s1, W / 2 + 60, H / 2) > g(s0, W / 2 + 60, H / 2), "bloom spreads a bright spot", "centre %d -> %d, 60 px away %d -> %d", g(s0, W / 2, H / 2), g(s1, W / 2, H / 2), g(s0, W / 2 + 60, H / 2),
         g(s1, W / 2 + 60, H / 2));
}

void test_limb_darkening_gpu(gfx::Offscreen& off) {
  const int W = 640, H = 640;
  auto make = [&](float flag) {
    const cam::Basis b = cam::look_at({0, 0, 0}, {1, 0, 0}, {0, 0, 1});
    gfx::SceneParams p = scene_base(b, 0.2 * M_PI / 180, W, H);
    auto put = [](float* d, Vec3 x, double w = 0) { d[0] = float(x.x); d[1] = float(x.y); d[2] = float(x.z); d[3] = float(w); };
    put(p.bodies[0].dir, {1, 0, 0}, 1000.0);   // far away, like the Sun: the disc-averaged mu is then 2/3, which the normalisation assumes
    p.bodies[0].phys[0] = 1.0f; p.bodies[0].phys[2] = 1.0f; p.bodies[0].phys[3] = 5772.0f;
    put(p.bodies[0].sun, {1, 0, 0}, 1.0);
    put(p.bodies[0].obs, {1, 0, 0}, 1.0);
    p.extra[3] = flag;
    return p;
  };
  const gfx::Shot flat = off.render(make(0.0f), 1.0f, W, H), dark = off.render(make(1.0f), 1.0f, W, H);
  double sf = 0, sd = 0;
  for (size_t i = 0; i < size_t(W) * H; ++i) { sf += flat.hdr[4 * i]; sd += dark.hdr[4 * i]; }
  const double centre = dark.hdr[4 * (size_t(H / 2) * W + W / 2)];
  // the disc radius is asin(1/3): find a pixel at ~97 % of it along +x for mu ~ 0.25
  const double f = cam::focal_px(0.2 * M_PI / 180, H), rpx = f * std::tan(std::asin(1.0 / 1000.0));
  const int xe = W / 2 + int(0.97 * rpx);
  const double mu = std::sqrt(1.0 - 0.97 * 0.97 * (rpx / f) * (rpx / f) * 9.0 * 0.0 - 0.0);  // (rough; the exact value is not needed for a monotonic check)
  (void)mu;
  const double edge = dark.hdr[4 * (size_t(H / 2) * W + xe)];
  report(std::abs(sd / sf - 1) < 0.01 && std::abs(centre - 1.25) < 0.02 && edge < 0.8, "Sun limb darkening", "disc flux ratio %.4f (must be 1), centre %.3f (1.25), near the limb %.3f", sd / sf, centre, edge);
}


// ---- the camera as the Session drives it (CPU only) ------------------------------------------------------------------------------------------

// A random mix of drags, wheel steps and body changes from the mouse side of the Session: image right stays perpendicular to the polar axis of
// the (blended) frame at every moment, the poles and the system view included; during the settle after a body change the target view is checked.
// This claim is for the view WITHOUT free look (yaw = pitch = 0): free look deliberately turns the camera away, see test_free_look_no_drift.
void test_session_no_roll() {
  std::mt19937 rng(5);
  std::uniform_real_distribution<double> u(-1, 1);
  double worst = 0;
  long frames = 0;
  for (const char* name : {"earth", "uranus", "venus", "sun", "io", "pluto", "neptune"}) {
    Session s;
    s.body = bodies::find(name);
    s.set_distance_radii(3.0);
    s.face_sun();
    for (int i = 0; i < 600; ++i) {
      if (i % 40 == 0) s.begin_drag();
      if (i % 40 == 30) s.end_drag();
      if (i % 40 < 30) s.drag_pixels(60 * u(rng), 60 * u(rng) + (i % 200 < 100 ? 8 : -8), 1280, 720);  // lat is pushed to both poles
      if (i % 17 == 0) s.wheel(6 * u(rng));
      if (i % 150 == 149) s.select(int(rng() % bodies::catalogue().size()));
      s.tick(1.0 / 60.0);
      const bool settling = s.cam.q_off.w != 1.0;  // the settle (q_off) deliberately carries the old view: only the target is bound to be roll free
      const cam::Basis b = settling ? orbitcam::target_basis(s.cam, s.frame()) : s.pose().basis;
      worst = std::max(worst, std::abs(dot(b.right, s.frame().z)));
      worst = std::max(worst, std::abs(norm(cross(b.right, b.up) + b.fwd)));
      ++frames;
    }
  }
  // whatever q_off does during a settle, the target basis (what it settles to) must never roll
  report(worst < 1e-9, "camera never rolls", "%ld frames over 7 bodies, drags, wheel and body changes (no free look); worst |right . pole| %.2e", frames, worst);
}

void test_session_drag_signs() {
  Session s;
  s.body = bodies::find("earth");
  s.set_distance_radii(3.0);
  s.orbit_turn_seconds = 0;
  s.begin_drag();
  const double lon0 = s.cam.lon, lat0 = s.cam.lat;
  s.drag_pixels(40, 0, 1280, 720);
  const bool right_ok = orbitcam::wrap_lon(s.cam.lon - lon0) < 0 && s.cam.lat == lat0;
  const double lon1 = s.cam.lon;
  s.drag_pixels(0, 40, 1280, 720);
  const bool down_ok = s.cam.lat > lat0 && s.cam.lon == lon1;
  for (int i = 0; i < 200; ++i) s.drag_pixels(0, 100, 1280, 720);
  const bool pole = s.cam.lat == M_PI / 2;
  s.drag_pixels(0, -2, 1280, 720);
  const bool leaves = s.cam.lat < M_PI / 2;
  s.end_drag();
  Session t;
  t.invert_mouse = true;
  t.orbit_turn_seconds = 0;
  t.begin_drag();
  const double tl = t.cam.lon;
  t.drag_pixels(40, 0, 1280, 720);
  const bool inverted = orbitcam::wrap_lon(t.cam.lon - tl) > 0;
  report(right_ok && down_ok && pole && leaves && inverted, "drag directions", "right decreases lon %s, down increases lat %s, stops at the pole %s, leaves at once %s, invert flips %s", right_ok ? "ok" : "NO", down_ok ? "ok" : "NO",
         pole ? "ok" : "NO", leaves ? "ok" : "NO", inverted ? "ok" : "NO");
}

// Zoom changes neither the time rate nor the camera's own orbit: simulated seconds per tick and longitude per tick stay exactly the same through
// many wheel steps, from the surface to the system view
void test_zoom_leaves_rates() {
  Session s;
  s.body = bodies::find("earth");
  s.set_distance_radii(3.0);
  s.rate = 60;
  const double dt = 1.0 / 60.0, want_lon = 2 * M_PI / 240.0 * dt;
  double worst_epoch = 0, worst_lon = 0;
  int ticks = 0, steps = 0;
  double max_w = 0;
  for (int i = 0; i < 1500; ++i) {
    if (i % 25 == 0 && steps < 80) { s.wheel(-5); ++steps; }  // out, 5 notches at a time (x e^0.5 each)
    const time::Epoch e0 = s.epoch;
    const double lon0 = s.cam.lon;
    s.tick(dt);
    worst_epoch = std::max(worst_epoch, std::abs(time::diff(s.epoch, e0) - s.rate * dt));
    worst_lon = std::max(worst_lon, std::abs(std::remainder(s.cam.lon - lon0, 2 * M_PI) - want_lon));
    max_w = std::max(max_w, s.system_w());
    ++ticks;
  }
  report(steps >= 5 && worst_epoch < 1e-9 && worst_lon < 1e-12 && s.rate == 60 && max_w == 1.0, "zoom leaves the rates alone",
         "%d wheel steps, distance %.3g R, w up to %.2f, %d ticks: worst epoch error %.1e s, worst longitude error %.1e rad, rate still %.0f", steps, s.distance_radii(), max_w, ticks, worst_epoch, worst_lon, s.rate);
}

// The orbit waits for the hand: no motion while dragging nor for 1 s after, then it resumes; inertia glides on
void test_orbit_pauses_for_drag() {
  Session s;
  s.set_distance_radii(3.0);
  s.paused = true;
  const double dt = 1.0 / 60.0;
  s.begin_drag();
  s.drag_pixels(10, 0, 1280, 720);
  const double lon_d = s.cam.lon;
  for (int i = 0; i < 30; ++i) s.tick(dt);       // holding still while dragging: 0.5 s
  const bool held = s.cam.lon == lon_d;
  s.end_drag();                                   // the cursor was still for 0.5 s: no inertia
  for (int i = 0; i < 50; ++i) s.tick(dt);        // 0.83 s after the release
  const bool still_held = s.cam.lon == lon_d;
  for (int i = 0; i < 30; ++i) s.tick(dt);        // past 1 s
  const bool resumed = std::abs(std::remainder(s.cam.lon - lon_d, 2 * M_PI)) > 0;
  report(held && still_held && resumed, "orbit pauses for a drag", "held while dragging %s, held 0.83 s after %s, resumed after 1 s %s (also with the time paused: orbit speed is real time)", held ? "yes" : "NO", still_held ? "yes" : "NO",
         resumed ? "yes" : "NO");
}

// Free look is local yaw then pitch about the camera's own axes. It turns the view away (so right is no longer perpendicular to the pole, by design),
// but it must not roll or drift: returning yaw and pitch to zero restores the basis exactly, in any order, and the basis stays a pure rotation.
void test_free_look_no_drift() {
  std::mt19937 rng(9);
  std::uniform_real_distribution<double> u(-1.4, 1.4);
  double worst_restore = 0, worst_orth = 0, worst_yaw_roll = 0;
  for (const char* name : {"earth", "uranus", "sun"}) {
    Session s;
    s.body = bodies::find(name);
    s.set_distance_radii(4.0);
    s.orbit_turn_seconds = 0;
    s.tick(5.0);
    const cam::Basis base = s.pose().basis;
    for (int i = 0; i < 300; ++i) {
      for (int k = 0; k < 6; ++k) {  // left-right then up-down, in many sizes and orders
        s.cam.yaw = u(rng); s.cam.pitch = (k % 2) ? u(rng) : 0.0;
        const cam::Basis b = s.pose().basis;
        worst_orth = std::max({worst_orth, std::abs(norm(b.right) - 1), std::abs(norm(cross(b.right, b.up) + b.fwd))});
        // yaw alone turns about the camera's up axis: up is untouched, so there is no roll at all
        if (s.cam.pitch == 0.0) worst_yaw_roll = std::max(worst_yaw_roll, norm(b.up - base.up));
      }
      s.cam.yaw = 0; s.cam.pitch = 0;
      const cam::Basis r = s.pose().basis;
      worst_restore = std::max({worst_restore, norm(r.fwd - base.fwd), norm(r.right - base.right), norm(r.up - base.up)});
    }
  }
  report(worst_restore == 0.0 && worst_orth < 1e-12 && worst_yaw_roll < 1e-12, "free look does not drift", "restore error %.1e, basis defect %.1e, yaw-only up change %.1e (all must vanish)", worst_restore, worst_orth, worst_yaw_roll);
}

// The camera never ends up inside a body: sunward zoom-outs through the focus blend, planets and moons at every distance, at several dates
void test_camera_outside_bodies() {
  const auto& cat = bodies::catalogue();
  std::mt19937 rng(21);
  std::uniform_real_distribution<double> u(-1, 1);
  long samples = 0, bad = 0;
  double worst = 1e30;
  auto check = [&](Session& s, const char* what) {
    const Vec3 p = s.observer().pos;
    for (size_t i = 0; i < cat.size(); ++i) {
      if (!s.shown(int(i))) continue;  // a small moon without moons.obe is not drawn and does not push the camera out (v3 block 7)
      const double ratio = norm(p - bodies::position(int(i), s.epoch)) / cat[i].radius;
      worst = std::min(worst, ratio);
      if (ratio < orbitcam::kMinRadii * (1 - 1e-9)) { if (bad++ < 5) std::printf("  inside %s (%.4f R) %s focus %s d %.3e\n", std::string(cat[i].name).c_str(), ratio, what, std::string(s.current().name).c_str(), s.cam.distance); }
    }
    ++samples;
  };
  for (const char* name : {"mercury", "earth", "neptune", "moon", "io", "sun"}) {
    for (const auto& date : {time::from_calendar(2026, 11, 23, 12, 0, 0), time::from_calendar(2030, 3, 9, 0, 0, 0), time::from_calendar(2036, 8, 1, 6, 0, 0)}) {
      Session s;
      s.body = bodies::find(name);
      s.set_epoch(date);
      const double R = s.current().radius;
      auto place = [&](double dist, Vec3 dir) { s.cam.distance = dist; s.cam.log_off = 0; s.set_direction(dir); };
      for (int i = 0; i < 2400; ++i) {  // random directions, log-uniform distance over the whole range
        Vec3 d{u(rng), u(rng), u(rng)};
        if (norm(d) < 0.1) continue;
        place(orbitcam::kMinRadii * R * std::pow(orbitcam::kMaxDistance / (orbitcam::kMinRadii * R), 0.5 * (u(rng) + 1)), normalize(d));
        check(s, "random");
      }
      for (int i = 0; i <= 3000; ++i) {  // exactly sunward and exactly towards every other body, densely over the distances around where it is
        const double D = std::max(1.0, s.sun_distance());
        place(0.05 * D * std::pow(25.0, i / 3000.0), s.sun_direction());
        check(s, "sunward");
      }
      for (size_t b = 0; b < cat.size(); ++b) {
        if (int(b) == s.body) continue;
        const Vec3 to = bodies::position(int(b), s.epoch) - s.body_position();
        for (int i = 0; i <= 400; ++i) { place(norm(to) * (0.9 + 0.2 * i / 400.0), normalize(to)); check(s, "towards a body"); }
      }
    }
  }
  report(bad == 0, "camera stays outside bodies", "%ld positions at 6 focus bodies x 3 dates (random, sunward, towards each body); closest approach %.4f R, %ld inside", samples, worst, bad);
}

// The camera's own position across select(): in the blended views it does not jump (only the view eases), at w = 0 the radii behaviour is kept,
// also when a settle is still running
void test_select_continuity() {
  auto pos = [](const Session& s) { return s.observer().pos; };
  double worst_jump = 0, worst_basis = 0;
  bool metres_kept = true, settled = true;
  int nblend = 0;
  Session s;
  s.body = bodies::find("earth");
  s.set_distance_radii(5e10 / s.current().radius);  // w > 0
  s.face_sun();
  s.orbit_turn_seconds = 0;
  const double w0 = s.system_w();
  for (int i = 0; i < 6; ++i) {
    const int next = bodies::find(i == 0 ? "mars" : i == 1 ? "earth" : i == 2 ? "venus" : i == 3 ? "mercury" : i == 4 ? "earth" : "mars");
    if (next == s.body) continue;
    s.cam.distance = (3e10 + 8e9 * i) ;  // back to the blended views (a settle from the last select may still be running)
    const Vec3 p0 = pos(s);
    const cam::Basis b0 = s.pose().basis;
    const double d_m = s.cam.distance;
    const double w_before = s.system_w();
    nblend += w_before > 0;
    s.select(next);
    worst_jump = std::max(worst_jump, norm(pos(s) - p0));
    const cam::Basis b1 = s.pose().basis;
    worst_basis = std::max({worst_basis, std::atan2(norm(cross(b0.fwd, b1.fwd)), dot(b0.fwd, b1.fwd)), std::atan2(norm(cross(b0.up, b1.up)), dot(b0.up, b1.up))});
    metres_kept = metres_kept && s.cam.distance == d_m;
    for (int k = 0; k < (i % 2 ? 7 : 700); ++k) s.tick(1.0 / 60.0);  // sometimes a settle is still running at the next select
    if (i % 2 == 0) settled = settled && s.cam.log_off == 0.0 && s.cam.q_off.w == 1.0;
  }
  // w = 0: the radii behaviour
  Session t;
  t.body = bodies::find("earth");
  t.set_distance_radii(3.0);
  t.orbit_turn_seconds = 0;
  t.select(bodies::find("moon"));
  const double radii = norm(t.pose().rel) / t.current().radius;
  report(w0 > 0 && nblend >= 4 && worst_jump < 1e-3 && worst_basis < 1e-9 && metres_kept && settled && std::abs(radii - 3.0) < 1e-9, "select keeps the camera in place",
         "w %.2f: position jump %.2e m, view jump %.1e rad, distance in metres kept %s, settles finish %s; at w = 0 displayed distance %.6f R (3 expected)", w0, worst_jump, worst_basis, metres_kept ? "yes" : "NO", settled ? "yes" : "NO", radii);
}

// start_hop from far away: the camera comes in to 3 R about the body through the settle, never jumping, and the hop leaves from there
void test_hop_start_far() {
  double worst_step = 0, jump_at_start = 0;
  bool ok = true;
  for (const double radii : {50.0, 1e4, 1e6}) {
    Session s;
    s.body = bodies::find("earth");
    s.set_distance_radii(radii);
    s.face_sun();
    s.orbit_turn_seconds = 0;
    const Vec3 body = s.body_position();
    const Vec3 p0 = s.observer().pos;
    const bool started = s.start_hop(bodies::find("mars"));
    jump_at_start = std::max(jump_at_start, norm(s.observer().pos - p0) / norm(p0 - body));
    Vec3 prev = s.observer().pos;
    int guard = 0;
    // The camera first comes in (Orbit, the view transition), then aligns. Judged in 1 ms steps, each against what the state at that step allows:
    // |dp| <= |d(distance)| + |dw| x (Sun distance) [the focus slides from the Sun to the body with w] + distance x (align turn 1.5 rad/s dt + |dw| x the angle
    // between the two frames) + the body's own motion; a jump of any size shows as a ratio far above 1.
    const double dt = 1.0 / 1000.0;
    double pd = s.cam.distance, pw = s.system_w();
    auto frame_q = [](const orbitcam::Frame& f) { const Vec3 e[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, g[3] = {f.x, f.y, f.z}; return quat::from_bases(e, g); };
    const double ang = quat::angle_between(frame_q(s.body_frame()), frame_q(orbitcam::frame_from_pole(bodies::ecliptic_to_icrf({0, 0, 1}))));
    while (s.mode != Mode::Trip && guard++ < 100000) {
      s.tick(dt);
      if (s.mode == Mode::Trip) break;
      const Vec3 p = s.observer().pos;
      const double dd = std::abs(s.cam.distance - pd), dw = std::abs(s.system_w() - pw);
      const double allowed = 1.05 * (dd + dw * s.sun_distance() + s.cam.distance * (1.5 * dt + dw * ang) + norm(bodies::state(s.body, s.epoch).v) * dt) + 1e-3;
      worst_step = std::max(worst_step, norm(p - prev) / allowed);
      pd = s.cam.distance; pw = s.system_w();
      prev = p;
    }
    const double start_r = norm(s.plan.start - s.body_position() ) / s.current().radius;
    ok = ok && started && s.mode == Mode::Trip && std::abs(start_r - 3.0) < 0.1;
  }
  // the destination nearly straight behind the far camera: the clearing must be done for the distance the ship leaves from (3 R), not the displayed one
  double min_gap = 1e30;
  int tracks = 0;
  for (const char* dest : {"mars", "moon", "jupiter", "venus", "mercury", "neptune"}) {
    for (const double off_deg : {0.0, 2.0, 5.0}) {
      Session s;
      s.body = bodies::find("earth");
      s.set_distance_radii(1e4);
      s.orbit_turn_seconds = 0;
      const int di = bodies::find(dest);
      const Vec3 u = normalize(bodies::position(di, s.epoch) - s.body_position());
      const Vec3 axis = normalize(cross(u, Vec3{0, 0, 1}));
      s.set_direction(quat::rotate(quat::from_axis_angle(axis, off_deg * M_PI / 180), -1.0 * u));  // within off_deg of the antipode of the destination
      s.start_hop(di);
      int guard = 0;
      while (s.mode != Mode::Trip && guard++ < 100000) s.tick(1.0 / 60.0);
      if (s.mode != Mode::Trip) { ok = false; continue; }
      const double R = bodies::catalogue()[size_t(s.trip_from)].radius;
      for (int k = 0; k <= 2000; ++k) {  // the first leg, along its whole length
        const trip::Pose px = trip::pose_at(s.plan, s.plan.prof.total_tau() * k / 2000.0);
        min_gap = std::min(min_gap, norm(px.pos - bodies::position(s.trip_from, time::advance(s.plan.t0, px.t))) / R);
      }
      ++tracks;
    }
  }
  ok = ok && min_gap >= 1.0;
  report(ok && jump_at_start < 1e-9 && worst_step < 1.0, "hop from a far camera", "from 50, 1e4, 1e6 R: first-frame jump %.1e of the distance, worst step %.2f of what the state at that step allows (distance, focus slide by w, turn, frame blend), hop leaves from 3 R; %d far tracks aimed through the origin never come closer than %.3f R to it", jump_at_start, worst_step, tracks, min_gap);
}

// Input hygiene in the Session: a settle still running when the planet is grabbed finishes fast, and the glide stops on select, hop and cancel
void test_input_hygiene() {
  const double dt = 1.0 / 60.0;
  auto after_select = [&](bool drag) {
    Session s;
    s.orbit_turn_seconds = 0;
    s.set_distance_radii(3.0);
    s.cam.log_off = 1.0;  // a settle in progress (e.g. just after a body change)
    if (drag) s.begin_drag();
    for (int i = 0; i < 18; ++i) s.tick(dt);
    return s.cam.log_off;
  };
  const double free_off = after_select(false), grabbed_off = after_select(true);
  auto gliding = [&] {
    Session s;
    s.orbit_turn_seconds = 0;
    s.begin_drag();
    for (int i = 0; i < 10; ++i) { s.drag_pixels(12, 3, 1280, 720); s.tick(dt); }
    s.end_drag();
    return s;
  };
  Session a = gliding(), b = gliding(), c = gliding(), d = gliding(), e = gliding();
  const double lon_a = a.cam.lon;
  a.tick(dt);
  const bool glides = a.cam.lon != lon_a;  // the glide works at all
  b.select(bodies::find("jupiter")); const double lb = b.cam.lon; b.tick(dt); b.tick(dt);
  c.start_hop(bodies::find("moon")); c.abort_hop(); const double lc = c.cam.lon; c.tick(dt); c.tick(dt);  // start_hop alone also turns the camera (the align): abort right away
  d.cancel_glide(); const double ld = d.cam.lon; d.tick(dt); d.tick(dt);
  e.start_hop(bodies::find("moon")); const double le0 = e.cam.lon; for (int i = 0; i < 3; ++i) e.tick(dt); e.abort_hop(); const double le = e.cam.lon; e.tick(dt); e.tick(dt); (void)le0;
  const bool stopped = b.cam.lon == lb && c.cam.lon == lc && d.cam.lon == ld && e.cam.lon == le;
  report(glides && stopped && std::abs(grabbed_off) < 0.5 * std::abs(free_off), "input hygiene", "glide runs %s and stops on select/hop/cancel/abort %s; settle after 0.3 s: log_off %.4f free vs %.4f while grabbed", glides ? "yes" : "NO", stopped ? "yes" : "NO", free_off, grabbed_off);
}

// Along a hop the image never rolls: from the up at departure, carried by the look, with no flips. Measured against the no-roll transport (the minimal
// rotation between consecutive looks), and the looks themselves must move smoothly. Includes a start where the look sweeps through the departure up.
struct HopRoll { double worst_roll = 0, worst_look = 0, worst_up_step = 0, at_leg_join = 0; };
HopRoll hop_roll(Session& s, int dest) {
  HopRoll out;
  s.hop_seconds = 30;
  s.start_hop(dest);
  int guard = 0;
  while (s.mode == Mode::Align && guard++ < 100000) s.tick(1.0 / 60.0);
  cam::Basis last_leg_end;
  bool have_end = false;
  for (int leg = 0; leg < 2 && s.mode == Mode::Trip; ++leg) {
    const int N = 5000;
    cam::Basis prev;
    for (int i = 0; i < N; ++i) {
      s.trip_tau = s.plan.prof.total_tau() * double(i) / N;  // like --at: jump straight there
      s.trip_t = s.plan.prof.coord_time(s.trip_tau);
      s.epoch = time::advance(s.plan.t0, s.trip_t);
      const cam::Basis b = s.observer().basis;
      if (i > 0) {
        const double step = std::acos(std::clamp(dot(prev.fwd, b.fwd), -1.0, 1.0));
        Vec3 up = prev.up;  // no-roll transport of the previous up to the new look
        const Vec3 ax = cross(prev.fwd, b.fwd);
        if (norm(ax) > 1e-15) up = quat::rotate(quat::from_axis_angle(ax, step), prev.up);
        const double rr = std::acos(std::clamp(dot(up, b.up), -1.0, 1.0));
        out.worst_roll = std::max(out.worst_roll, rr);
        out.worst_look = std::max(out.worst_look, step);
        out.worst_up_step = std::max(out.worst_up_step, std::acos(std::clamp(dot(prev.up, b.up), -1.0, 1.0)));
      } else if (have_end) {
        out.at_leg_join = std::max(std::acos(std::clamp(dot(last_leg_end.fwd, b.fwd), -1.0, 1.0)), std::acos(std::clamp(dot(last_leg_end.up, b.up), -1.0, 1.0)));
      }
      prev = b;
    }
    last_leg_end = prev; have_end = true;
    if (!s.via_pending) break;
    s.trip_tau = s.plan.prof.total_tau();
    s.tick(0.0);  // begins the second leg
  }
  return out;
}

void test_hop_no_roll() {
  struct Pair { const char* from; const char* to; time::Epoch date; };
  const Pair pairs[] = {{"earth", "moon", time::from_calendar(2026, 11, 23, 12, 0, 0)}, {"earth", "mars", time::from_calendar(2027, 5, 1, 0, 0, 0)}, {"earth", "jupiter", time::from_calendar(2026, 11, 23, 12, 0, 0)},
                        {"earth", "jupiter", time::from_calendar(2026, 7, 29, 12, 0, 0)} /* detour: two legs */, {"mars", "venus", time::from_calendar(2029, 2, 2, 0, 0, 0)}, {"jupiter", "io", time::from_calendar(2031, 9, 9, 0, 0, 0)},
                        {"saturn", "titan", time::from_calendar(2028, 1, 1, 0, 0, 0)}, {"neptune", "triton", time::from_calendar(2033, 6, 6, 0, 0, 0)}, {"uranus", "earth", time::from_calendar(2035, 3, 3, 0, 0, 0)},
                        {"mercury", "pluto", time::from_calendar(2024, 4, 4, 0, 0, 0)}, {"sun", "earth", time::from_calendar(2026, 11, 23, 12, 0, 0)}, {"moon", "earth", time::from_calendar(2032, 12, 12, 0, 0, 0)},
                        {"pluto", "charon", time::from_calendar(2030, 7, 7, 0, 0, 0)}, {"venus", "sun", time::from_calendar(2026, 1, 1, 0, 0, 0)}};
  HopRoll worst;
  int n = 0, through_up = 0;
  auto fold = [&](const HopRoll& r) {
    worst.worst_roll = std::max(worst.worst_roll, r.worst_roll); worst.worst_look = std::max(worst.worst_look, r.worst_look);
    worst.worst_up_step = std::max(worst.worst_up_step, r.worst_up_step); worst.at_leg_join = std::max(worst.at_leg_join, r.at_leg_join);
  };
  for (const Pair& p : pairs) {
    Session s;
    s.body = bodies::find(p.from);
    s.set_epoch(p.date);
    s.set_distance_radii(3.0);
    s.face_sun();
    const HopRoll hr = hop_roll(s, bodies::find(p.to));
    fold(hr);
    ++n;
  }
  // the look sweeping through the departure up: put the camera where the departure "north" points at the destination
  {
    Session s;
    s.body = bodies::find("earth");
    s.set_epoch(time::from_calendar(2026, 11, 23, 12, 0, 0));
    s.set_distance_radii(3.0);
    const int dest = bodies::find("mars");
    const Vec3 to = normalize(bodies::position(dest, s.epoch) - s.body_position());
    double best = -2; double bl = 0, bt = 0;
    for (int i = 0; i < 360; i += 2) for (int j = -88; j <= 88; j += 2) {  // choose lon/lat so that up (north) is closest to the direction of travel while the camera is clear
      const double lon = i * M_PI / 180 - M_PI, lat = j * M_PI / 180;
      const Vec3 up = orbitcam::north(s.frame(), lon, lat);
      const double sc = dot(up, to) - std::abs(dot(orbitcam::direction(s.frame(), lon, lat), to));
      if (sc > best) { best = sc; bl = lon; bt = lat; }
    }
    s.cam.lon = bl; s.cam.lat = bt;
    const double align = dot(orbitcam::north(s.frame(), bl, bt), to);
    fold(hop_roll(s, dest));
    ++n; through_up = align > 0.95;
    std::printf("info  sweep-through-up start: departure up . direction of travel = %.3f\n", align);
  }
  // with a fixed up hint the roll residual was ~ the look step itself near a flip; carried up: only the director's small off-plane motion remains
  report(through_up && worst.worst_roll < 0.01 && worst.worst_up_step < 0.2 && worst.at_leg_join < 0.05, "hop never rolls", "%d hops, worst roll vs no-roll transport %.4f rad per step (look moved at most %.4f), worst up step %.4f rad, leg join %.4f rad", n,
         worst.worst_roll, worst.worst_look, worst.worst_up_step, worst.at_leg_join);
}

// Jupiter is behind the Sun (conjunction, 2026-07-29): the straight track from Earth passes through it, so the hop detours via a waypoint, keeps clear of every body, and still arrives
void test_hop_waypoint() {
  Session s;
  s.set_epoch(time::from_calendar(2026, 7, 29, 12, 0, 0));
  s.face_sun();
  const int sun = 0, jup = bodies::find("jupiter");
  // sanity: the direct track would clear nothing: Sun between Earth and Jupiter
  const Vec3 pe = bodies::position(s.body, s.epoch), pj = bodies::position(jup, s.epoch), ps = bodies::position(sun, s.epoch);
  const double line_miss = norm(cross(ps - pe, normalize(pj - pe)));
  s.hop_seconds = 30;
  s.start_hop(jup);
  int frames = 0;
  while (s.mode == Mode::Align && frames++ < 100000) s.tick(1.0 / 60.0);
  const bool detoured = s.via_pending;
  double min_sun = 1e30;
  int legs = 1, guard = 0;
  bool was_leg2 = false;
  while (s.mode == Mode::Trip && guard++ < 1000000) {
    const auto ob = s.observer();
    min_sun = std::min(min_sun, norm(ob.pos - bodies::position(sun, s.epoch)));
    if (s.via_leg2 && !was_leg2) { ++legs; was_leg2 = true; }
    s.tick(1.0 / 30.0);
  }
  const double keep = 10.0 * bodies::catalogue()[size_t(sun)].radius;
  report(line_miss < keep && detoured && legs == 2 && min_sun > keep && s.mode == Mode::Orbit && s.body == jup, "hop detours around the Sun",
         "straight line misses the Sun by %.2e m (keep-out %.2e m), detour %s, %d legs, closest approach to the Sun %.2e m, arrived at %s", line_miss, keep, detoured ? "planned" : "NOT planned", legs, min_sun,
         std::string(s.current().name).c_str());
}

// ---- object exposure: one gain for reflected light, rings, atmospheres and unresolved flux; never the Sun, the sky or city lights ------------------
void put4(float* d, Vec3 x, double w = 0) { d[0] = float(x.x); d[1] = float(x.y); d[2] = float(x.z); d[3] = float(w); }
size_t count_diff(const gfx::Shot& a, const gfx::Shot& b, double rel, double abs_tol, const std::vector<char>* mask = nullptr, bool want_in_mask = true) {
  size_t bad = 0;
  for (size_t i = 0; i < size_t(a.hdr.size() / 4); ++i) {
    if (mask && bool((*mask)[i]) != want_in_mask) continue;
    for (int c = 0; c < 3; ++c) bad += std::abs(a.hdr[4 * i + c] - b.hdr[4 * i + c]) > rel * std::abs(b.hdr[4 * i + c]) + abs_tol;
  }
  return bad;
}

void test_exposure_gpu(gfx::Offscreen& off) {
  const int W = 640, H = 360;
  const double fov = 30 * M_PI / 180;
  const double sky_angle = off.sky_texel_angle();  // 0 when the map is not installed: the checks on the sky then SKIP instead of passing against an empty sky
  const bool have_sky = sky_angle > 0;
  // 1. a lit planet at the origin and a Sun-like emitter beside it; gain 1 against the closed-form Lambert value, gain g against g times it
  {
    const double D = 6.0, albedo = 0.5;
    const Vec3 pos{-D, 0, 0}, sun = normalize(Vec3{-0.7, 0.4, 0.3}), B = 10.0 * Vec3{std::cos(0.31), std::sin(0.31), 0.0} + Vec3{0, 0, 0};
    const cam::Basis b = cam::look_at(pos, {0, 0, 0}, {0, 0, 1});
    auto make = [&](double gain) {
      gfx::SceneParams p = scene_base(b, fov, W, H);
      p.gain[0] = float(gain);
      p.skyp[0] = 1; p.skyp[1] = float(sky_angle);
      const Vec3 c = (1.0 / D) * (Vec3{0, 0, 0} - pos);
      put4(p.bodies[0].dir, c, D);
      p.bodies[0].phys[0] = 1.0f; p.bodies[0].phys[1] = float(albedo); p.bodies[0].phys[2] = 0.0f; p.bodies[0].phys[3] = 5772.0f;
      put4(p.bodies[0].sun, sun, 1.0); put4(p.bodies[0].obs, c, 1.0);
      const Vec3 e = B - pos;  // the emitter: radiance 3, far enough to be a resolved disc beside the planet
      put4(p.bodies[1].dir, normalize(e), norm(e));
      p.bodies[1].phys[0] = 1.0f; p.bodies[1].phys[2] = 3.0f; p.bodies[1].phys[3] = 5772.0f;
      put4(p.bodies[1].sun, {1, 0, 0}, 1.0); put4(p.bodies[1].obs, normalize(e), 1.0);
      p.motion2[3] = 2;
      return p;
    };
    const double gains[] = {1.0, 2.0, 0.25};
    gfx::Shot shots[3];
    for (int k = 0; k < 3; ++k) shots[k] = off.render(make(gains[k]), 1.0f, W, H);
    std::vector<char> planet(size_t(W) * H, 0), emitter(size_t(W) * H, 0);
    size_t n_planet = 0, n_emit = 0, bad_cpu = 0;
    double worst = 0;
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) {
        const Vec3 d = cam::pixel_ray(b, x + 0.5, y + 0.5, W, H, fov);
        const size_t i = size_t(y) * W + x;
        const cam::Hit h = cam::ray_sphere(pos, d, 1.0);
        const Vec3 e = B - pos;
        const bool on_emitter = norm(cross(d, normalize(e))) < 0.97 / norm(e) && dot(d, e) > 0;
        const bool near_limb = std::abs(norm(cross(pos, d)) - 1.0) < 4e-3;  // hit or miss is decided by float rounding there
        if (near_limb || (norm(cross(d, normalize(e))) > 0.9 / norm(e) && norm(cross(d, normalize(e))) < 1.1 / norm(e))) { planet[i] = emitter[i] = 2; continue; }
        if (h.hit) {
          planet[i] = 1; ++n_planet;
          const Vec3 nrm = pos + h.t * d;
          const double want = albedo * std::max(dot(nrm, sun), 0.0);
          const double got = shots[0].hdr[4 * i];
          worst = std::max(worst, std::abs(got - want));
          bad_cpu += std::abs(got - want) > 0.01 * want + 2e-4;
        } else if (on_emitter) { emitter[i] = 1; ++n_emit; }
      }
    // mask: 1 = planet. Sky pixels = neither planet, emitter nor a skipped edge.
    std::vector<char> sky(size_t(W) * H, 0);
    for (size_t i = 0; i < sky.size(); ++i) sky[i] = planet[i] == 0 && emitter[i] == 0;
    size_t bad_ratio = 0, bad_sky = 0, bad_sun = 0, n_sky = 0;
    for (int k = 1; k < 3; ++k) {
      for (size_t i = 0; i < sky.size(); ++i) {
        const double g1 = shots[0].hdr[4 * i], gk = shots[k].hdr[4 * i];
        if (planet[i] == 1) bad_ratio += std::abs(gk - gains[k] * g1) > 2e-3 * gk + 1e-5;
        if (emitter[i] == 1) bad_sun += gk != g1;
        if (sky[i]) { for (int c = 0; c < 3; ++c) bad_sky += shots[k].hdr[4 * i + c] != shots[0].hdr[4 * i + c]; if (k == 1) ++n_sky; }
      }
    }
    report(bad_cpu == 0 && n_planet > 5000, "exposure: gain 1 is the Lambert value", "%zu planet pixels vs 0.5 max(n.s,0), worst |diff| %.2e, %zu bad", n_planet, worst, bad_cpu);
    report(bad_ratio == 0 && n_planet > 5000, "exposure: gain scales the lit disc", "gains 2 and 0.25 on %zu planet pixels, %zu off by more than 0.2 %%", n_planet, bad_ratio);
    report(bad_sun == 0 && n_emit > 500, "exposure: Sun unchanged", "%zu Sun-disc pixels, %zu differ between gains 1, 2 and 0.25", n_emit, bad_sun);
    if (have_sky) report(bad_sky == 0 && n_sky > 50000, "exposure: sky unchanged", "%zu sky pixels, %zu values differ", n_sky, bad_sky);
    else std::printf("SKIP exposure: sky unchanged     no sky map installed (an empty sky would pass vacuously)\n");
  }
  // 2. rings: a black planet, so only the ring radiance shows; the whole image scales by the gain. With a sky behind: the part of the sky seen through no ring does not change.
  {
    const double R = 58232e3, D = 7.0 * R;
    const Vec3 dirc = normalize(Vec3{0.8, 0.1, 0.45}), sun = normalize(Vec3{-0.9, 0.2, 0.25});
    const Vec3 pos = D * dirc;
    const cam::Basis b = cam::look_at(pos, {0, 0, 0}, {0, 0, 1});
    auto make = [&](double gain, bool with_sky) {
      gfx::SceneParams p = scene_base(b, 50 * M_PI / 180, W, H);
      p.gain[0] = float(gain);
      p.skyp[1] = with_sky ? float(sky_angle) : 0.0f;
      const Vec3 c = (-1.0 / D) * pos;
      put4(p.bodies[0].dir, c, D);
      p.bodies[0].phys[0] = float(R); p.bodies[0].phys[1] = 0.0f; p.bodies[0].phys[2] = 0.0f; p.bodies[0].phys[3] = 5772.0f;
      put4(p.bodies[0].sun, sun, 1.0); put4(p.bodies[0].obs, c, 1.0);
      p.rings[0].pole[0] = 0; p.rings[0].pole[1] = 0; p.rings[0].pole[2] = 1; p.rings[0].pole[3] = 0;
      p.rings[0].misc[0] = 0; p.rings[0].misc[1] = float(rings::kSystems[0].omega); p.rings[0].misc[2] = float(rings::kSystems[0].inner_km); p.rings[0].misc[3] = float(rings::kSystems[0].outer_km);
      return p;
    };
    const gfx::Shot r1 = off.render(make(1.0, false), 1.0f, W, H), r3 = off.render(make(3.0, false), 1.0f, W, H);
    size_t bright = 0;
    for (size_t i = 0; i < size_t(W) * H; ++i) bright += r1.hdr[4 * i] > 0.05f;
    std::vector<char> ring_px(size_t(W) * H, 0);
    // geometric mask (a faint ring can round to zero in half precision): the ray meets the ring annulus' plane inside the outer radius, or the planet
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) {
        const Vec3 d = cam::pixel_ray(b, x + 0.5, y + 0.5, W, H, 50 * M_PI / 180);
        const double t = -pos.z / d.z;
        const bool in_plane = t > 0 && norm(pos + t * d) / 1e3 < 1.05 * rings::kSystems[0].outer_km;
        ring_px[size_t(y) * W + x] = in_plane || cam::ray_sphere(pos, d, 1.05 * R).hit;
      }
    // scale check: r3 = 3 r1
    gfx::Shot r1x3 = r1;
    for (auto& v : r1x3.hdr) v *= 3.0f;
    const size_t bad = count_diff(r3, r1x3, 2e-3, 1e-5);
    // with a sky: where the gain-1 image has no ring, a gain of 3 changes nothing
    const gfx::Shot s0 = off.render(make(1.0, true), 1.0f, W, H), s3 = off.render(make(3.0, true), 1.0f, W, H);
    const size_t bad_bg = count_diff(s3, s0, 0.0, 0.0, &ring_px, false);
    report(bad == 0 && bright > 300, "exposure: ring radiance scales", "%zu bright ring pixels scale by 3, %zu off by more than 0.2 %%", bright, bad);
    if (have_sky) report(bad_bg == 0, "exposure: sky behind rings", "%zu pixels off the rings change with a sky behind", bad_bg);
    else std::printf("SKIP exposure: sky behind rings  no sky map installed\n");
  }
  // 3. atmosphere: surface, in-scatter and all, scale; the sky behind the shell does not
  {
    const double R = 6.371e6, D = 4.0 * R;
    const Vec3 pos{D, 0, 0}, sun = normalize(Vec3{0.7, 0.5, 0.3});
    const cam::Basis b = cam::look_at(pos, {0, 0, 0}, {0, 0, 1});
    const atmosphere::Params ap = atmosphere::for_body("earth");
    auto make = [&](double gain, bool with_sky) {
      gfx::SceneParams p = scene_base(b, 40 * M_PI / 180, W, H);
      p.gain[0] = float(gain);
      p.skyp[1] = with_sky ? float(sky_angle) : 0.0f;
      const Vec3 c{-1, 0, 0};
      put4(p.bodies[0].dir, c, D);
      p.bodies[0].phys[0] = float(R); p.bodies[0].phys[1] = 0.3f; p.bodies[0].phys[2] = 0.0f; p.bodies[0].phys[3] = 5772.0f;
      put4(p.bodies[0].sun, sun, 1.0); put4(p.bodies[0].obs, c, 1.0);
      p.bodies[0].atm0[0] = float(ap.H_rayleigh); p.bodies[0].atm0[1] = float(ap.H_mie); p.bodies[0].atm0[2] = float(ap.top); p.bodies[0].atm0[3] = float(ap.g);
      put4(p.bodies[0].atm1, ap.beta_rayleigh); put4(p.bodies[0].atm2, ap.beta_mie); put4(p.bodies[0].atm3, ap.beta_abs);
      put4(p.bodies[0].atm4, ap.beta_ozone, 1 + atmosphere::lut_layer("earth"));
      return p;
    };
    const gfx::Shot a1 = off.render(make(1.0, false), 1.0f, W, H), a2 = off.render(make(2.0, false), 1.0f, W, H);
    gfx::Shot a1x2 = a1;
    for (auto& v : a1x2.hdr) v *= 2.0f;
    const size_t bad = count_diff(a2, a1x2, 1e-3, 1e-6);
    size_t glow = 0;  // limb glow outside the disc
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) {
        const Vec3 d = cam::pixel_ray(b, x + 0.5, y + 0.5, W, H, 40 * M_PI / 180);
        glow += !cam::ray_sphere(pos, d, R).hit && a1.hdr[4 * (size_t(y) * W + x) + 2] > 0.01f;
      }
    std::vector<char> any(size_t(W) * H, 0);  // rays that cross the shell (the in-scatter at its rim can round to zero in half precision)
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) {
        const Vec3 d = cam::pixel_ray(b, x + 0.5, y + 0.5, W, H, 40 * M_PI / 180);
        any[size_t(y) * W + x] = norm(cross(pos, d)) < 1.02 * (R + ap.top);
      }
    const gfx::Shot k0 = off.render(make(1.0, true), 1.0f, W, H), k2 = off.render(make(2.0, true), 1.0f, W, H);
    const size_t bad_bg = count_diff(k2, k0, 0.0, 0.0, &any, false);
    report(bad == 0 && glow > 40, "exposure: atmosphere scales", "gain 2: %zu limb-glow pixels, %zu values off by more than 0.1 %%", glow, bad);
    if (have_sky) report(bad_bg == 0, "exposure: sky behind atmosphere", "%zu sky pixels outside the shell change", bad_bg);
    else std::printf("SKIP exposure: sky behind atmos. no sky map installed\n");
  }
  // 4. an unresolved body: Lambert flux scales, a self-luminous one does not
  {
    const int w = 128, h = 128;
    const cam::Basis b = cam::look_at({0, 0, 0}, {1, 0, 0}, {0, 0, 1});
    auto flux = [&](double gain, double emit) {
      gfx::SceneParams p = scene_base(b, 0.5 * M_PI / 180, w, h);
      p.gain[0] = float(gain);
      put4(p.bodies[0].dir, {1, 0, 0}, 2000.0);
      p.bodies[0].phys[0] = 1.0f; p.bodies[0].phys[1] = 0.4f; p.bodies[0].phys[2] = float(emit); p.bodies[0].phys[3] = 5772.0f;
      put4(p.bodies[0].sun, {-1, 0, 0}, 1.0);   // the Sun behind the camera side: full phase
      put4(p.bodies[0].obs, {1, 0, 0}, 1.0);
      const gfx::Shot s = off.render(p, 1.0f, w, h);
      double sum = 0;
      for (size_t i = 0; i < size_t(w) * h; ++i) sum += s.hdr[4 * i];
      return sum;
    };
    const double f1 = flux(1.0, 0), f4 = flux(4.0, 0), e1 = flux(1.0, 2.0), e4 = flux(4.0, 2.0);
    const double omega = M_PI / (2000.0 * 2000.0), mean_rad = (2.0 / 3.0) * 0.4;  // full phase: Phi = 1
    const double pixel = 2 * std::tan(0.25 * M_PI / 180) / h, pix_sr = pixel * pixel;
    const double want = mean_rad * omega / pix_sr;  // sum of radiance over pixels = flux / pixel solid angle
    report(std::abs(f1 / want - 1) < 0.02 && std::abs(f4 / f1 - 4.0) < 4e-3 && e4 == e1, "exposure: unresolved flux", "flux %.4e vs closed form %.4e (gain 1); gain 4 / gain 1 = %.4f; Sun-like source %.4e vs %.4e", f1, want, f4 / f1, e4, e1);
  }
  // 5. city lights are not metered: a night-side pixel keeps its radiance, the day side scales. A flat synthetic surface and night map stand in for the textures.
  {
    sky::Skymap flat;
    flat.w = 8; flat.h = 4;
    flat.rgb.assign(size_t(flat.w) * flat.h * 3, 0x3C00);  // 1.0 in half
    off.set_surface(&flat);
    off.set_extra(1, &flat);
    const double D = 4.0, night = 0.5;
    const Vec3 pos{-D, 0, 0}, sun = normalize(Vec3{0.3, 0.5, 0.8});  // the near side of the planet is lit only partly
    const cam::Basis b = cam::look_at(pos, {0, 0, 0}, {0, 0, 1});
    auto make = [&](double gain) {
      gfx::SceneParams p = scene_base(b, 30 * M_PI / 180, W, H);
      p.gain[0] = float(gain);
      const Vec3 c{1, 0, 0};
      put4(p.bodies[0].dir, c, D);
      p.bodies[0].phys[0] = 1.0f; p.bodies[0].phys[1] = 0.5f; p.bodies[0].phys[3] = 5772.0f;
      put4(p.bodies[0].sun, sun, 1.0); put4(p.bodies[0].obs, c, 1.0);
      p.rot0[0] = 1; p.rot1[1] = 1; p.rot2[2] = 1;
      p.surf[0] = float(2 * M_PI / flat.w); p.surf[1] = 0; p.surf[2] = 1;
      p.extra[1] = float(night);
      return p;
    };
    const gfx::Shot n1 = off.render(make(1.0), 1.0f, W, H), n3 = off.render(make(3.0), 1.0f, W, H);
    size_t dark_n = 0, lit_n = 0, bad_dark = 0, bad_lit = 0;
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) {
        const Vec3 d = cam::pixel_ray(b, x + 0.5, y + 0.5, W, H, 30 * M_PI / 180);
        const cam::Hit h = cam::ray_sphere(pos, d, 1.0);
        if (!h.hit) continue;
        const double ns = dot(pos + h.t * d, sun);
        const size_t o = 4 * (size_t(y) * W + x);
        if (ns < -0.12) { ++dark_n; bad_dark += n3.hdr[o] != n1.hdr[o] || std::abs(n1.hdr[o] - night) > 2e-3; }
        else if (ns > 0.12) { ++lit_n; bad_lit += std::abs(n3.hdr[o] - 3.0 * n1.hdr[o]) > 2e-3 * n3.hdr[o] + 1e-5; }
      }
    off.set_surface(nullptr);
    off.set_extra(1, nullptr);
    report(bad_dark == 0 && bad_lit == 0 && dark_n > 3000 && lit_n > 3000, "exposure: city lights unchanged", "%zu night pixels stay at %.2f, %zu lit pixels scale by 3; %zu and %zu bad", dark_n, night, lit_n, bad_dark, bad_lit);
  }
}

// Body culling (Session::scene sends the shader only the bodies that can touch the screen) must not change one bit of the image: fixed scenes, a hop at
// 0.9999 c (aberration moves bodies across the sky) and 200 random looks around. Non-vacuous: some scenes must actually drop bodies.
void test_body_culling(gfx::Offscreen& off) {
  struct Case { std::string name; Session s; int w, h; };
  std::vector<Case> cases;
  const double aspect = 16.0 / 9;
  auto base = [] { Session s; s.set_epoch(time::from_calendar(2026, 12, 19, 12, 0, 0)); return s; };
  { Session s = base(); s.set_distance_radii(3); cases.push_back({"earth 3 R", s, 640, 360}); }
  { Session s = base(); s.select(bodies::find("saturn")); s.set_distance_radii(3); s.cam.lat = 0.35; cases.push_back({"saturn rings", s, 640, 360}); }
  for (const auto v : {views::View::Moons, views::View::System}) {
    Session s = base();
    s.set_aspect(aspect);
    s.select(bodies::find("jupiter"));
    s.go_to(v, aspect);
    for (int i = 0; i < 120; ++i) s.tick(1.0 / 60);
    cases.push_back({v == views::View::Moons ? "jupiter moons view" : "system view", s, 640, 360});
  }
  for (const double at : {0.02, 0.5, 0.97}) {
    Session s = base();
    s.hop_beta = 0.9999;
    s.start_hop(bodies::find("jupiter"));
    for (int i = 0; i < 100000 && s.mode == Mode::Align; ++i) s.tick(1.0 / 60);
    s.trip_tau = at * s.plan.prof.total_tau();
    s.trip_t = s.plan.prof.coord_time(s.trip_tau);
    s.epoch = time::advance(s.plan.t0, s.trip_t);
    s.tick(0.0);
    cases.push_back({"hop at " + std::to_string(int(100 * at)) + " % of ship time", s, 640, 360});
  }
  std::mt19937 rng(7);
  std::uniform_real_distribution<double> yaw(-M_PI, M_PI), pitch(-1.4, 1.4), fov(20, 120);
  for (int k = 0; k < 200; ++k) {
    Session s = cases[size_t(k % 4)].s;  // earth, saturn, the moons view, the system view
    s.cam.yaw = yaw(rng); s.cam.pitch = pitch(rng); s.fov_deg = fov(rng);
    cases.push_back({"random look " + std::to_string(k), s, 160, 90});
  }
  int differ = 0, dropped_scenes = 0, worst_kept = 0, total = int(bodies::catalogue().size());
  std::string first_bad;
  for (Case& c : cases) {
    c.s.cull_bodies = false;
    const Scene all = c.s.scene(c.w, c.h);
    c.s.cull_bodies = true;
    const Scene some = c.s.scene(c.w, c.h);
    const gfx::Shot a = off.render(all.params, all.exposure, c.w, c.h), b = off.render(some.params, some.exposure, c.w, c.h);
    const bool same = a.hdr.size() == b.hdr.size() && std::memcmp(a.hdr.data(), b.hdr.data(), a.hdr.size() * sizeof a.hdr[0]) == 0;
    if (!same) { ++differ; if (first_bad.empty()) first_bad = c.name; }
    dropped_scenes += some.drawn < all.drawn;
    if (c.name.rfind("random", 0) != 0) {
      std::printf("  info culling %-26s %2d of %2d bodies drawn%s\n", c.name.c_str(), some.drawn, all.drawn, same ? "" : "  IMAGE DIFFERS");
      worst_kept = std::max(worst_kept, some.drawn);
    }
  }
  report(differ == 0 && dropped_scenes > 100, "body culling is invisible", "%zu scenes (%d random looks), %d differ%s%s; %d drop bodies (of %d in the catalogue)", cases.size(), 200, differ,
         first_bad.empty() ? "" : ", first: ", first_bad.c_str(), dropped_scenes, total);
}

// The Earth's night side at the default settings (physical and automatic exposure): the city lights must be clearly visible. Regression of 2026-11-25: the
// lights had a radiance of 0.004 (0.4 % of a full-sun white surface: sRGB 11 of 255 at the brightest texel), invisible against the sky.
void test_city_lights_visible(gfx::Offscreen& off) {
  Session probe;
  apply_textures("earth", off, probe);
  if (probe.night_gain <= 0 || probe.surf_texel_angle <= 0) {
    std::printf("SKIP city lights visible         night map or day map not installed (run tools/fetch_textures.sh, or set OHOP_DATA); an untextured Earth would fail vacuously\n");
    return;
  }
  const int W = 1280, H = 720;
  for (const bool automatic : {false, true}) {
    Session s;
    s.body = bodies::find("earth");
    s.set_epoch(time::from_calendar(2026, 11, 24, 23, 0, 0));  // local midnight over Europe, Africa and the Near East
    s.night_gain = probe.night_gain; s.cloud_strength = probe.cloud_strength; s.surf_texel_angle = probe.surf_texel_angle; s.surf_luma = probe.surf_luma;
    // with the 24K day map and the 43K night tiles installed the maps live in the tiled bindings: without these flags the shader reads the empty
    // single-image bindings and the night side is black (found 2026-12-19 when omarchy got the v2 data)
    s.surf_tiled = probe.surf_tiled; s.night_tiled = probe.night_tiled;
    s.set_distance_radii(3);
    s.set_direction(-1.0 * s.sun_direction());  // looking at the hemisphere that faces away from the Sun
    s.fov_deg = 40;
    s.auto_exposure = automatic;
    const Scene sc = s.scene(W, H);
    const gfx::Shot shot = off.render(sc.params, sc.exposure, W, H);
    const double rpx = cam::sphere_pixel_radius(1.0, 3.0, s.fov_deg * M_PI / 180, H);
    std::vector<double> shown;  // displayed value (clip, sRGB OETF) of the disc pixels well inside the limb
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) {
        const double dx = x + 0.5 - W / 2.0, dy = y + 0.5 - H / 2.0;
        if (dx * dx + dy * dy > 0.8 * 0.8 * rpx * rpx) continue;
        const double c = std::clamp(double(shot.hdr[4 * (size_t(y) * W + x) + 1]), 0.0, 1.0);
        shown.push_back(c <= 0.0031308 ? 12.92 * c : 1.055 * std::pow(c, 1 / 2.4) - 0.055);
      }
    std::sort(shown.begin(), shown.end());
    const double p99 = shown[size_t(0.99 * double(shown.size() - 1))], mx = shown.back();
    size_t lit = 0;
    for (double v : shown) lit += v >= 0.15;
    const double frac = double(lit) / double(shown.size());
    // clearly visible: the brightest city cores reach at least 40 % of the display range and 0.1 % of the disc is lit city
    report(mx >= 0.40 && frac >= 0.001, "city lights visible", "%s exposure: %zu disc px, p99 %.3f, max %.3f, %.2f %% of px >= 0.15", automatic ? "auto    " : "physical", shown.size(), p99, mx, 100 * frac);
  }
}

// the per-frame gain: 2^stops x (auto: kMeterTarget / (albedo x sunlight relative to 1 au) of the body in focus; the Sun and an opt-out give 1)
void test_exposure_session() {
  const auto& cat = bodies::catalogue();
  auto want_auto = [&](const Session& s, int i) {
    if (cat[size_t(i)].parent < 0) return 1.0;
    const double irr = std::pow(bodies::kAu / norm(bodies::position(0, s.epoch) - bodies::position(i, s.epoch)), 2);
    return kMeterTarget / (cat[size_t(i)].albedo * irr);
  };
  Session s;
  const Scene off_scene = s.scene(640, 360);
  const bool optout = s.object_gain() == 1.0 && off_scene.params.gain[0] == 1.0f && off_scene.exposure == 1.0f;
  s.exposure_stops = 2;
  const double g_stops = s.object_gain();
  s.exposure_stops = 0;
  s.auto_exposure = true;
  double worst = 0;
  for (const char* nm : {"earth", "mars", "jupiter", "neptune", "moon", "sun"}) {
    s.body = bodies::find(nm);
    const double g = s.object_gain();
    worst = std::max(worst, std::abs(g / want_auto(s, s.body) - 1));
    if (std::string(nm) == "sun") worst = std::max(worst, std::abs(g - 1.0));
  }
  s.body = bodies::find("neptune");
  const Scene ns = s.scene(640, 360);
  s.exposure_stops = 1;
  const double g_both = s.object_gain();
  s.exposure_stops = 0;
  report(optout && g_stops == 4.0 && worst < 1e-12 && ns.exposure == 1.0f && std::abs(ns.params.gain[0] / want_auto(s, s.body) - 1) < 1e-6 && std::abs(g_both / (2 * want_auto(s, s.body)) - 1) < 1e-12, "exposure: object gain", "opt-out exactly 1, 2 stops = %.1f, auto matches target/(albedo E) to %.1e (Neptune %.1f, tone-map exposure 1), stops multiply only the gain", g_stops, worst, ns.params.gain[0]);
  // in a hop the gain moves from the origin's to the destination's in log
  Session h;
  h.auto_exposure = true;
  h.hop_seconds = 30;
  const int jup = bodies::find("jupiter");
  const int origin = h.body;
  h.start_hop(jup);
  int guard = 0;
  while (h.mode == Mode::Align && guard++ < 100000) h.tick(1.0 / 60.0);
  bool ok = h.mode == Mode::Trip;
  double worst_blend = 0, prev = std::log(h.object_gain()), g_start = h.object_gain();
  int mono = 0, n = 0;
  while (h.mode == Mode::Trip && guard++ < 1000000) {
    h.tick(1.0 / 30.0);
    if (h.mode != Mode::Trip) break;
    const double w = std::clamp(h.trip_t / h.plan.prof.total_coord_time(), 0.0, 1.0);
    const double want = std::exp((1 - w) * std::log(want_auto(h, origin)) + w * std::log(want_auto(h, jup)));
    worst_blend = std::max(worst_blend, std::abs(h.object_gain() / want - 1));
    const double lg = std::log(h.object_gain());
    mono += lg < prev - 1e-9;
    prev = lg;
    ++n;
  }
  report(ok && n > 100 && worst_blend < 1e-9 && mono == 0 && std::abs(g_start / want_auto(h, origin) - 1) < 1e-3, "exposure: log blend in a hop", "Earth -> Jupiter, %d frames, worst deviation from the log blend %.1e, non-monotonic steps %d", n, worst_blend, mono);
  // a detoured hop (Jupiter behind the Sun) has two legs with separate clocks: the gain must stay continuous across the waypoint and end at the destination's
  {
    Session d;
    d.auto_exposure = true;
    d.set_epoch(time::from_calendar(2026, 7, 29, 12, 0, 0));
    d.hop_seconds = 30;
    d.start_hop(jup);
    int gd = 0;
    while (d.mode == Mode::Align && gd++ < 100000) d.tick(1.0 / 60.0);
    const int from = d.trip_from;
    double prev_g = d.object_gain(), worst_step = 0, prev_w = -1;
    int legs = d.via_pending ? 1 : 0, ticks = 0, back = 0;
    bool was2 = false;
    while (d.mode == Mode::Trip && gd++ < 1000000) {
      d.tick(1.0 / 120.0);
      if (d.mode != Mode::Trip) break;
      if (d.via_leg2 && !was2) { ++legs; was2 = true; }
      const double g = d.object_gain();
      worst_step = std::max(worst_step, std::abs(std::log(g / prev_g)));
      const double lo = std::log(want_auto(d, from)), hi = std::log(want_auto(d, jup));
      const double wnow = (std::log(g) - lo) / (hi - lo);
      back += wnow < prev_w - 1e-3;
      prev_w = wnow; prev_g = g; ++ticks;
    }
    const double g_end = d.object_gain();
    report(d.mode == Mode::Orbit && legs == 2 && ticks > 500 && worst_step < 0.03 && back == 0 && std::abs(g_end / want_auto(d, jup) - 1) < 1e-9, "exposure: gain across a waypoint",
           "blocked track Earth -> Jupiter, %d legs, %d ticks, largest step %.4f in log, %d backward steps, ends at the destination gain (ratio %.9f)", legs, ticks, worst_step, back, g_end / want_auto(d, jup));
  }
}

// ---- views, selection, hop from any view (task 4) ------------------------------------------------------------------------------------------------
using views::View;

Session view_session(const char* body, double aspect, View v, bool instant = true) {
  Session s;
  s.body = bodies::find(body);
  s.set_distance_radii(3.0);
  s.face_sun();
  s.go_to(v, aspect, instant);
  return s;
}

// the moons of a planet; with a date, only those that exist then (without moons.obe the small moons do not, and the views ignore them)
std::vector<int> moons_of(int planet, const time::Epoch* t = nullptr) {
  std::vector<int> m;
  const auto& cat = bodies::catalogue();
  for (int i = 0; i < int(cat.size()); ++i)
    if (cat[size_t(i)].parent == planet && planet > 0 && (!t || bodies::exists(i, *t))) m.push_back(i);
  return m;
}

// every view must put its orbits inside the window, tightly, from any longitude at the latitude it was requested at (the camera orbit turns the longitude)
void test_view_fit() {
  const auto& cat = bodies::catalogue();
  struct Shape { int w, h; };
  int cases = 0, bad = 0, clamped = 0, loose = 0;
  double worst_fill = 0, min_fill = 1e9, worst_expect = 0;
  for (const Shape& sh : {Shape{2560, 1440}, Shape{1000, 1000}, Shape{810, 1440}, Shape{3810, 2097}}) {
    const double aspect = double(sh.w) / sh.h, fov = 40 * M_PI / 180;
    for (const char* name : {"earth", "jupiter", "neptune", "sun", "moon", "saturn"}) {
      for (const View v : {View::Planet, View::Moons, View::System}) {
        Session s = view_session(name, aspect, v);
        if (v == View::Planet) { bad += std::abs(s.cam.distance / s.current().radius - 3.0) > 1e-9; ++cases; continue; }
        if (v == View::Moons && moons_of(s.body, &s.epoch).empty()) continue;
        for (const double lat : {0.0, 0.4, -0.9, 1.3}) {
          s.cam.lat = lat;
          s.go_to(v, aspect, true);  // fits at the camera's own latitude
          // the orbits to be seen: the moons about the planet, or Neptune about the Sun
          std::vector<std::pair<int, int>> orbits;
          if (v == View::Moons) for (const int m : moons_of(s.body, &s.epoch)) orbits.push_back({m, s.body});
          else orbits.push_back({bodies::find("neptune"), 0});
          std::vector<Vec3> pts;
          for (const auto& [idx, c] : orbits) {
            const kepler::State a = bodies::state(idx, s.epoch), pc = bodies::state(c, s.epoch);
            const kepler::OrbitShape osh = kepler::orbit_shape(a.r - pc.r, a.v - pc.v, cat[size_t(c)].gm + cat[size_t(idx)].gm);
            for (int j = 0; j < 360; ++j) pts.push_back(osh.point(2 * M_PI * j / 360));
          }
          const orbitcam::Frame f = s.frame();
          const double d = s.cam.distance, d_exact = views::fit_points(pts, f.x, f.y, f.z, lat, fov, aspect, 1.0, 360);  // touches the edge: margin 1, every 1 degree of longitude
          const bool at_limit = d >= orbitcam::kMaxDistance * 0.999999;
          double fill = 0, expect = 0;
          for (int k = 0; k < 90; ++k) {
            s.cam.lon = 2 * M_PI * (k + 0.37) / 90;
            const orbitcam::Pose pose = s.pose();
            const Vec3 u = -1.0 * pose.basis.fwd;
            for (const Vec3& p : pts) {
              double px, py;
              ++cases;
              // the point relative to the camera is p - rel (the focus is at the origin of p)
              const bool vis = cam::project(pose.basis, p - pose.rel, fov, sh.w, sh.h, px, py);
              const double r = vis ? std::max(std::abs(px - 0.5 * sh.w) / (0.5 * sh.w), std::abs(py - 0.5 * sh.h) / (0.5 * sh.h)) : 1e9;
              fill = std::max(fill, r);
              // closed form of the same ratio: depth d - p.u, offsets along right and up
              const double z = norm(pose.rel) - dot(p, u), th = std::tan(0.5 * fov) * aspect, tv = std::tan(0.5 * fov);
              expect = std::max(expect, std::max(std::abs(dot(p, pose.basis.right)) / (th * z), std::abs(dot(p, pose.basis.up)) / (tv * z)));
            }
          }
          worst_expect = std::max(worst_expect, std::abs(fill - expect));
          if (at_limit) {
            ++clamped;
            // clamped: the overshoot is exactly what the missing distance implies; it is none when the exact fit (margin 1) is still within the limit
            bad += (d_exact <= d * (1 + 1e-9)) ? fill > 1.0 + 1e-9 : fill < 1.0;
            bad += std::abs(fill - expect) > 1e-6;
          } else {
            bad += fill > 1.0 / views::kFitMargin + 1e-3;  // inside with its margin at every longitude
            loose += fill < 0.9 / views::kFitMargin;       // and tight: the worst longitude fills at least 90 % of what the margin leaves
            bad += std::abs(fill - expect) > 1e-6;
          }
          worst_fill = std::max(worst_fill, fill);
          min_fill = std::min(min_fill, fill);
        }
      }
    }
  }
  report(bad == 0 && loose == 0 && cases > 5000, "views fit their orbits", "%d samples, 4 window shapes, 6 bodies, 4 latitudes, 90 longitudes: %d outside the margin, %d loose; tightest view fills %.3f of the half-window (margin 1.08 -> 0.926 at the worst longitude), worst %.3f; %d at the 150 au limit; projection vs closed form %.1e", cases, bad, loose, min_fill, worst_fill, clamped, worst_expect);
}

// the views with the UI bars on: every orbit point of the Moons and system views stays inside the free area (between the bars, inside the width), from any
// longitude, at any latitude the camera is at when the view is asked for (the poles included), on wide, square and tall windows
void test_view_fit_bars() {
  const auto& cat = bodies::catalogue();
  struct Shape { int w, h; };
  int cases = 0, bad = 0;
  double worst = 0;
  std::string first;
  for (const Shape& sh : {Shape{2560, 1440}, Shape{1000, 1000}, Shape{810, 1440}, Shape{640, 480}}) {
    const double aspect = double(sh.w) / sh.h, fov = 40 * M_PI / 180;
    for (const double inset : {0.0, 0.08, 0.2}) {
      for (const View v : {View::Moons, View::System}) {
        for (const double lat : {0.0, 0.4, 1.2, M_PI / 2, -M_PI / 2}) {
          Session s;
          s.body = bodies::find("jupiter");
          s.set_distance_radii(3.0);
          s.ui_inset = inset;
          s.cam.lat = lat;
          s.go_to(v, aspect, true);
          if (s.cam.distance >= orbitcam::kMaxDistance * 0.999999) continue;  // the 150 au limit: a very tall window shows less than all of the system
          for (int k = 0; k < 36; ++k) {
            s.cam.lon = 2 * M_PI * (k + 0.37) / 36;
            const orbitcam::Pose pose = s.pose();
            const Vec3 cp = s.focus_position() + pose.rel;
            for (int i = 1; i < int(cat.size()); ++i) {
              if (!(v == View::Moons ? cat[size_t(i)].parent == s.body : i == bodies::find("neptune"))) continue;
              const int c = cat[size_t(i)].parent;
              const kepler::State st = bodies::state(i, s.epoch), cs = bodies::state(c, s.epoch);
              const kepler::OrbitShape osh = kepler::orbit_shape(st.r - cs.r, st.v - cs.v, cat[size_t(c)].gm + cat[size_t(i)].gm);
              for (int j = 0; j < 72; ++j) {
                double px, py;
                ++cases;
                const bool vis = cam::project(pose.basis, cs.r + osh.point(2 * M_PI * j / 72) - cp, fov, sh.w, sh.h, px, py);
                const double over = vis ? std::max({inset * sh.h - py, py - (1 - inset) * sh.h, -px, px - sh.w}) : 1e9;
                worst = std::max(worst, over);
                if (over > 0.5) { ++bad; if (first.empty()) first = std::string(v == View::Moons ? "moons" : "system") + " " + std::to_string(sh.w) + "x" + std::to_string(sh.h) + " inset " + std::to_string(inset) + " lat " + std::to_string(lat) + " by " + std::to_string(over) + " px"; }
              }
            }
          }
        }
      }
    }
  }
  // the camera is dragged to another latitude after the view was asked for: the fit follows (the poles included), until the wheel takes the distance over
  {
    const int W = 1000, H = 1000;
    const double aspect = double(W) / H, fov = 40 * M_PI / 180, inset = 0.08;
    auto overshoot = [&](Session& m) {  // worst distance (px) of a Jupiter moon orbit point outside the free area, over longitudes
      double worst = 0;
      for (int k = 0; k < 36; ++k) {
        m.cam.lon = 2 * M_PI * (k + 0.37) / 36;
        const orbitcam::Pose pose = m.pose();
        const Vec3 cp = m.focus_position() + pose.rel;
        for (int i = 1; i < int(cat.size()); ++i) {
          if (cat[size_t(i)].parent != m.body) continue;
          const kepler::State st = bodies::state(i, m.epoch), cs = bodies::state(m.body, m.epoch);
          const kepler::OrbitShape osh = kepler::orbit_shape(st.r - cs.r, st.v - cs.v, cat[size_t(m.body)].gm + cat[size_t(i)].gm);
          for (int j = 0; j < 72; ++j) {
            double px, py;
            if (!cam::project(pose.basis, cs.r + osh.point(2 * M_PI * j / 72) - cp, fov, W, H, px, py)) return 1e9;
            worst = std::max(worst, std::max({inset * H - py, py - (1 - inset) * H, -px, px - double(W)}));
          }
        }
      }
      return worst;
    };
    auto fresh = [&]() { Session m; m.body = bodies::find("jupiter"); m.set_distance_radii(3.0); m.ui_inset = inset; m.go_to(View::Moons, aspect, true); return m; };
    Session m = fresh();
    const double d0 = m.cam.distance;
    for (int i = 0; i < 120; ++i) m.tick(1.0 / 60);
    const bool steady = m.cam.distance == d0;  // nothing moves while the latitude does not
    m.cam.lat = M_PI / 2;
    for (int i = 0; i < 240; ++i) m.tick(1.0 / 60);
    const double dragged = overshoot(m);
    m.cam.lat = 0.0;
    for (int i = 0; i < 240; ++i) m.tick(1.0 / 60);
    const double back = overshoot(m);
    Session w = fresh();
    w.wheel(1);
    for (int i = 0; i < 60; ++i) w.tick(1.0 / 60);
    const double d_w = w.cam.distance;
    w.cam.lat = M_PI / 2;
    for (int i = 0; i < 120; ++i) w.tick(1.0 / 60);
    const bool wheel_owns = w.cam.distance == d_w;
    Session q;  // pole-on, where the height limits the fit: the bars grow (a card opened) and the fit follows
    q.body = bodies::find("jupiter"); q.set_distance_radii(3.0); q.ui_inset = inset; q.cam.lat = M_PI / 2; q.go_to(View::Moons, aspect, true);
    const double d_pole = q.cam.distance;
    q.ui_inset = 0.2;
    for (int i = 0; i < 240; ++i) q.tick(1.0 / 60);
    const bool bars_follow = q.cam.distance > d_pole * 1.01;
    if (!(steady && dragged <= 0.5 && back <= 0.5 && wheel_owns)) std::printf("  debug view refit: steady %d, overshoot at the pole %.2f px, back at the equator %.2f px, wheel owns %d\n", steady, dragged, back, wheel_owns);
    report(steady && dragged <= 0.5 && back <= 0.5 && wheel_owns && bars_follow, "view refit follows latitude", "Moons view of Jupiter on a 1000x1000 window with 8 %% bars: dragged to the pole it overflows by %.2f px after the refit, back to the equator %.2f px; nothing moves at a constant latitude; the wheel keeps the distance it set; bigger bars push the pole-on fit out (%.3f -> %.3f Gm)", dragged, back, d_pole / 1e9, q.cam.distance / 1e9);
  }
  if (!first.empty()) std::printf("  debug view fit bars: %s\n", first.c_str());
  report(bad == 0 && cases > 20000, "views fit between the bars", "%d orbit points, 4 window shapes, 3 bar sizes, 5 latitudes down to the poles: %d outside the free area, worst overshoot %.3f px", cases, bad, worst);
}

void test_view_rules() {
  const double a = 16.0 / 9;
  bool ok = true;
  // a moon selected: the Moons view focuses its parent
  Session m = view_session("moon", a, View::Moons, false);
  ok = ok && m.body == bodies::find("earth") && m.has_moons() && m.mode == Mode::Orbit;
  // no moons: refused, with a reason, nothing moved
  Session mars = view_session("venus", a, View::Planet);  // v3: Mars has Phobos and Deimos (with moons.obe); Venus has no moon
  const double d0 = mars.cam.distance;
  const std::string why = mars.go_to(View::Moons, a);
  ok = ok && !why.empty() && !mars.has_moons() && mars.cam.distance == d0 && !mars.transitioning() && mars.body == bodies::find("venus");
  const std::string sun_why = view_session("sun", a, View::Planet).go_to(View::Moons, a);
  ok = ok && !sun_why.empty();
  // ... and from a moon, the other two views stay on the moon
  Session moon = view_session("moon", a, View::Planet);
  ok = ok && moon.go_to(View::System, a, true).empty() && moon.body == bodies::find("moon");
  // current_view follows the actual distance, whoever moved it
  Session e = view_session("earth", a, View::Planet);
  bool follows = e.current_view(a) == View::Planet;
  for (const View v : {View::Moons, View::System, View::Planet}) { e.cam.distance = e.view_distance(v, a); follows = follows && e.current_view(a) == v; }
  e.cam.distance = e.view_distance(View::Planet, a);
  e.wheel(-30);
  for (int i = 0; i < 300; ++i) e.tick(1.0 / 60.0);
  follows = follows && e.current_view(a) == View::Moons;   // 20 x farther than 3 R: nearer in log distance to the Moons view than to either end
  Session nm = view_session("venus", a, View::Planet);
  for (const double f : {1.0, 1e3, 1e6}) { nm.cam.distance = nm.view_distance(View::Planet, a) * f; follows = follows && nm.current_view(a) != View::Moons; }
  report(ok && follows, "view rules", "moon -> Moons focuses %s; no moons refused (\"%s\"); current_view follows the distance and wheel zoom", std::string(bodies::catalogue()[size_t(m.body)].name).c_str(), why.c_str());
}

Vec3 cam_pos(const Session& s) { return s.camera_position(); }

void test_view_transition() {
  const double a = 16.0 / 9, dt = 1.0 / 1000.0;  // fine steps: continuity is judged at a resolution the zoom (up to 18 e-folds per second at its peak) cannot outrun
  Session s = view_session("earth", a, View::Planet);
  s.paused = true;
  const time::Epoch t0 = s.epoch;
  const double d0 = s.cam.distance;
  s.go_to(View::System, a);
  const double target = s.view_distance(View::System, a);
  bool mono = true, finite = true, started_still = s.cam.distance == d0 && s.transitioning();
  double prev = s.cam.distance, worst_step = 0, worst_turn = 0;
  Vec3 pp = cam_pos(s);
  cam::Basis pb = s.pose().basis;
  int frames = 0;
  while (s.transitioning() && frames < 5000) {
    s.tick(dt);
    ++frames;
    mono = mono && s.cam.distance >= prev * (1 - 1e-12);
    prev = s.cam.distance;
    const Vec3 p = cam_pos(s);
    finite = finite && std::isfinite(norm(p)) && std::isfinite(s.cam.distance);
    worst_step = std::max(worst_step, norm(p - pp) / std::max(s.cam.distance, norm(pp - s.focus_position())));
    const cam::Basis b = s.pose().basis;
    worst_turn = std::max({worst_turn, std::atan2(norm(cross(pb.fwd, b.fwd)), dot(pb.fwd, b.fwd)), std::atan2(norm(cross(pb.up, b.up)), dot(pb.up, b.up))});
    pp = p; pb = b;
  }
  const bool arrived = std::abs(std::log(s.cam.distance / target)) < 1e-9 && s.current_view(a) == View::System;
  const bool paused_ok = time::diff(s.epoch, t0) == 0.0;
  const bool duration = frames >= 990 && frames <= 1010;
  // a second request half-way continues from where the camera is
  Session r = view_session("earth", a, View::Planet);
  r.paused = true;
  r.go_to(View::System, a);
  for (int i = 0; i < 400; ++i) r.tick(dt);
  const Vec3 before = cam_pos(r);
  const cam::Basis bb = r.pose().basis;
  const double mid = r.cam.distance;
  r.go_to(View::Planet, a);
  const double jump = norm(cam_pos(r) - before) / mid, bjump = std::atan2(norm(cross(bb.fwd, r.pose().basis.fwd)), dot(bb.fwd, r.pose().basis.fwd));
  double pr = r.cam.distance;
  bool down = true;
  int rf = 0;
  while (r.transitioning() && rf < 5000) { r.tick(dt); ++rf; down = down && r.cam.distance <= pr * (1 + 1e-12); pr = r.cam.distance; }
  const bool back = std::abs(r.cam.distance / r.current().radius - 3.0) < 1e-9 && rf >= 990 && rf <= 1010;
  // the user acting interrupts it: wheel, drag, select, a new distance
  int interrupted = 0;
  for (int k = 0; k < 8; ++k) {
    Session i = view_session("earth", a, View::Planet);
    i.paused = k >= 4;
    i.go_to(View::System, a);
    for (int j = 0; j < 150; ++j) i.tick(dt);
    const double at = i.cam.distance;
    if (k % 4 == 0) i.wheel(1);
    if (k % 4 == 1) i.begin_drag();
    if (k % 4 == 2) i.select(bodies::find("mars"));
    if (k % 4 == 3) i.set_distance_radii(5);
    interrupted += !i.transitioning() && at > d0;
  }
  report(started_still && mono && finite && arrived && paused_ok && duration && worst_step < 0.08 && worst_turn < 0.01 && jump < 1e-9 && bjump < 1e-9 && down && back && interrupted == 8, "view transition",
         "3 R -> system while paused: %d 1 ms steps, monotonic, per-frame step %.3f of the distance, view turn %.4f rad, time untouched; request at 0.4 s continues (jump %.1e), returns in %d frames; %d of 8 interruptions (paused or not) cancel it", frames, worst_step, worst_turn, jump, rf, interrupted);
}

void test_view_hop() {
  const double a = 16.0 / 9, dt = 1.0 / 1000.0;
  bool ok = true;
  double worst = 0;
  int orbit_frames = 0;
  for (const View v : {View::Moons, View::System}) {
    Session s = view_session("earth", a, v);
    s.orbit_turn_seconds = 0;
    const bool started = s.start_hop(bodies::find("mars"));
    ok = ok && started && s.mode == Mode::Orbit && s.hop_pending() && s.transitioning();
    Vec3 pp = cam_pos(s);
    int guard = 0;
    while (s.mode == Mode::Orbit && guard++ < 1000) {
      s.tick(dt);
      if (s.mode != Mode::Orbit) break;
      ++orbit_frames;
      const Vec3 p = cam_pos(s);
      worst = std::max(worst, norm(p - pp) / s.cam.distance);
      pp = p;
    }
    ok = ok && s.mode == Mode::Align && !s.hop_pending() && std::abs(s.cam.distance / s.current().radius - 3.0) < 1e-6;
    guard = 0;
    while (s.mode == Mode::Align && guard++ < 100000) s.tick(dt);
    ok = ok && s.mode == Mode::Trip && std::abs(norm(s.plan.start - s.body_position()) / s.current().radius - 3.0) < 0.1;
  }
  // acting before it has arrived cancels the hop (paused or not): wheel, drag, select, another view, abort, a new distance; abort stops the zoom-in too
  int cancelled = 0, trials = 0;
  for (const bool paused : {false, true}) {
    for (int k = 0; k < 6; ++k) {
      Session c = view_session("earth", a, View::System);
      c.paused = paused;
      c.start_hop(bodies::find("mars"));
      for (int i = 0; i < 200; ++i) c.tick(dt);
      const bool pending = c.hop_pending() && c.transitioning();
      if (k == 0) c.wheel(1);
      if (k == 1) c.begin_drag();
      if (k == 2) c.select(bodies::find("jupiter"));
      if (k == 3) c.go_to(View::Planet, a);
      if (k == 4) c.abort_hop();
      if (k == 5) c.set_distance_radii(5);
      const bool stopped_now = !c.hop_pending() && (k == 3 || !c.transitioning());  // abort, wheel, drag, select, new distance also stop the zoom
      for (int i = 0; i < 3000; ++i) c.tick(dt);
      ++trials;
      cancelled += pending && stopped_now && c.mode == Mode::Orbit && !c.hop_pending() && !c.transitioning();
    }
  }
  ok = ok && cancelled == trials;
  // from the moment Travel is requested the orbit lines are gone
  Session lp = view_session("earth", a, View::System);
  const int before_lines = [&] { OverlayOptions o; return build_overlay(lp, 2560, 1440, o).lines_built; }();
  lp.start_hop(bodies::find("mars"));
  for (int i = 0; i < 50; ++i) lp.tick(dt);
  const Overlay ol = build_overlay(lp, 2560, 1440, OverlayOptions{});
  ok = ok && before_lines > 0 && lp.hop_pending() && ol.lines_built == 0 && ol.lines.empty();
  // near the planet there is nothing to wait for
  Session n = view_session("earth", a, View::Planet);
  n.start_hop(bodies::find("mars"));
  ok = ok && n.mode == Mode::Align && !n.hop_pending();
  ok = ok && worst < 0.08;
  report(ok && orbit_frames > 1500, "hop from any view", "from the Moons and system views the camera comes in over %d 1 ms steps in Orbit mode (per-step %.2f of the distance), then aligns and leaves from 3 R; %d of %d interruptions (paused or not) cancel the pending hop; no lines while it is pending; at 3 R it aligns at once", orbit_frames, worst, cancelled, trials);
}

void test_view_epoch_end() {
  const eph::Ephemeris* x = bodies::ephemeris();
  if (!x) { report(true, "views at the ephemeris end", "no ephemeris loaded: skipped"); return; }
  const double a = 16.0 / 9;
  bool finite = true, stopped = true, notice = false;
  for (const char* name : {"earth", "jupiter"}) {
    Session s = view_session(name, a, View::Planet);
    s.set_epoch(x->end());
    s.rate = 2.6e6;
    s.go_to(View::Moons, a);
    for (int i = 0; i < 300; ++i) {
      if (i == 100) s.go_to(View::System, a);
      s.tick(1.0 / 60.0);
      const Scene sc = s.scene(1280, 720);
      const Overlay ov = build_overlay(s, 1280, 720, OverlayOptions{});
      finite = finite && std::isfinite(norm(s.camera_position())) && std::isfinite(s.cam.distance) && std::isfinite(sc.params.fwd[0]) && std::isfinite(sc.params.view[0]);
      for (const OverlayLine& l : ov.lines) for (const OverlayPoint& p : l.pts) finite = finite && std::isfinite(p.x) && std::isfinite(p.y);
      for (const OverlayLabel& l : ov.labels) finite = finite && std::isfinite(l.x) && std::isfinite(l.y);
    }
    stopped = stopped && time::diff(s.epoch, x->end()) == 0.0;
    notice = notice || !s.notice.empty();
  }
  report(finite && stopped && notice, "views at the ephemeris end", "fast time against the last date, view changes during it: time stops at the end with the notice, every camera, scene and overlay value is finite");
}

// the pixel a body should appear at: its RETARDED position, projected with the camera of the scene
bool expected_px(const Session& s, int idx, int w, int h, double& px, double& py) {
  const orbitcam::Pose p = s.pose();
  const Vec3 cp = s.focus_position() + p.rel;
  auto at = [&](const time::Epoch& e) { return bodies::position(idx, e); };
  const Vec3 pb = s.light_time ? lighttime::retarded(at, s.epoch, cp).pos : at(s.epoch);
  return cam::project(p.basis, pb - cp, s.fov_deg * M_PI / 180, w, h, px, py);
}

const OverlayLabel* label_of(const Overlay& o, int body) {
  for (const OverlayLabel& l : o.labels) if (l.body == body) return &l;
  return nullptr;
}

void test_view_markers() {
  const int W = 2560, H = 1440;
  const double a = double(W) / H;
  const int moon = bodies::find("moon"), earth = bodies::find("earth"), sun = 0;
  bool ok = true;
  // Moons view of Earth, looking across the orbit: the Moon is a fixed-size marker at its retarded position, with a label; Earth (a resolved disc) has no label of its own
  Session s = view_session("earth", a, View::Moons);
  s.set_direction(normalize(cross(bodies::position(moon, s.epoch) - s.body_position(), Vec3{0, 0, 1})));
  Overlay ov = build_overlay(s, W, H, OverlayOptions{});
  const OverlayLabel* lm = label_of(ov, moon);
  double px = 0, py = 0;
  const bool have = lm && expected_px(s, moon, W, H, px, py);
  const double err = have ? std::hypot(lm->x - px, lm->y - py) : 1e9;
  const bool m_ok = have && lm->marker && lm->show_text && lm->radius_px < views::kMarkerPx && err < 1e-3;
  if (!m_ok) std::printf("  debug moon: have %d marker %d text %d radius %.2f err %.4f\n", have, have && lm->marker, have && lm->show_text, lm ? lm->radius_px : -1.0f, err);
  ok = ok && m_ok;
  const OverlayLabel* le = label_of(ov, earth);
  if (le && (le->marker || le->show_text)) std::printf("  debug earth own label shown: radius %.2f\n", le->radius_px);
  ok = ok && (!le || (!le->marker && !le->show_text));
  // the same in the planet view: no own label, no marker
  Session p = view_session("earth", a, View::Planet);
  const Overlay op = build_overlay(p, W, H, OverlayOptions{});  // kept alive: label_of returns a pointer into it
  const OverlayLabel* lp = label_of(op, earth);
  ok = ok && (!lp || (!lp->marker && !lp->show_text));
  // hidden behind the focus body: no marker (and nothing to pick)
  Session h = view_session("earth", a, View::Moons);
  h.set_direction(-1.0 * (bodies::position(moon, h.epoch) - h.body_position()));
  const Overlay oh = build_overlay(h, W, H, OverlayOptions{});
  if (label_of(oh, moon)) std::printf("  debug moon behind earth still labelled\n");
  ok = ok && label_of(oh, moon) == nullptr;
  // the system view: the planet itself is a marker with its own label; the Sun too
  Session y = view_session("earth", a, View::System);
  const Overlay oy = build_overlay(y, W, H, OverlayOptions{});
  const OverlayLabel* ye = label_of(oy, earth);
  const OverlayLabel* ys = label_of(oy, sun);
  ok = ok && ye && ye->marker && ye->show_text && ys && ys->marker;
  // the Sun's disc is a marker too from here, and the Moon (a tenth of a pixel from Earth) has its marker but no text over the others
  // labels: each shown text sits in its own box (a free side of its marker), no two boxes overlap, the Sun is always labelled, and a text is dropped only
  // when all four sides are taken by texts of the same or a higher class (selected, Sun, planets, moons)
  int dropped = 0, shown = 0;
  bool overlap = false, priority = true;
  const OverlayOptions dflt;
  auto box_of = [](const OverlayLabel& l) { return LabelBox{l.tx, l.ty, l.tx + l.tw, l.ty + l.th}; };
  for (const OverlayLabel& l : oy.labels) { dropped += l.show_text ? 0 : 1; shown += l.show_text ? 1 : 0; }
  for (size_t i = 0; i < oy.labels.size(); ++i)
    for (size_t j = i + 1; j < oy.labels.size(); ++j)
      if (oy.labels[i].show_text && oy.labels[j].show_text) overlap = overlap || box_of(oy.labels[i]).overlaps(box_of(oy.labels[j]));
  for (const OverlayLabel& d : oy.labels) {
    if (d.show_text) { priority = priority && d.tw > 0; continue; }
    for (const LabelBox& cand : label_candidates(d, dflt)) {
      bool beaten = false;
      for (const OverlayLabel& k : oy.labels) if (k.show_text && k.body != d.body && cand.overlaps(box_of(k)) && label_class(y, k.body) <= label_class(y, d.body)) beaten = true;
      if (!beaten) { std::printf("  debug %s dropped with a free side\n", std::string(bodies::catalogue()[size_t(d.body)].name).c_str()); priority = false; }
    }
  }
  const bool own_wins = ye && ye->show_text && ys && ys->show_text;  // the Sun keeps its text too, on a free side
  ok = ok && priority && own_wins;
  ok = ok && dropped > 0 && !overlap;
  ok = ok && distance_text(6e9) == "6.0 million km" && distance_text(3.8e8) == "380000 km" && distance_text(0.2 * bodies::kAu).find("au") != std::string::npos && distance_text(0.05 * bodies::kAu).find("au") == std::string::npos;  // below 0.1 au: km, never "0.04 au"
  report(ok, "markers and labels", "Moons view: Moon marker %.4f px from its retarded position, no own label on a resolved Earth, nothing behind the focus; system view: own and Sun labelled, %d texts shown, %d dropped, none overlap", err, shown, dropped);
}

void test_view_pick() {
  const int W = 2560, H = 1440;
  bool ok = true;
  // synthetic: the front-most wins, the radius is at least 12 px, resolved discs count by their pixel radius
  Overlay o;
  auto item = [&](int body, float x, float y, float r, float dist) { OverlayLabel l; l.body = body; l.x = x; l.y = y; l.radius_px = r; l.dist = dist; o.labels.push_back(l); };
  item(1, 100, 100, 2, 5e9f);    // small, far
  item(2, 105, 100, 2, 1e9f);    // small, nearer
  item(3, 500, 500, 80, 1e8f);   // a resolved disc
  item(4, 500, 500, 2, 9e9f);    // a marker behind that disc
  item(5, 900, 300, 2, 1e9f);
  ok = ok && o.pick(103, 100) == 2 && o.pick(100, 100) == 2;           // both in range: the nearer to the camera
  ok = ok && o.pick(100 - 11, 100) == 1 && o.pick(100 - 13, 100) == -1;  // 12 px minimum radius (body 2 is 5 px further: out at 17)
  ok = ok && o.pick(500 + 70, 500) == 3 && o.pick(500 + 85, 500) == -1;  // a disc counts by its own radius
  ok = ok && o.pick(500, 500) == 3;                                       // the nearer one under the cursor
  ok = ok && o.pick(900 + 11.9f, 300) == 5 && o.pick(900 + 12.1f, 300) == -1;
  // real: the Moon's marker in the Moons view of Earth
  const int moon = bodies::find("moon");
  Session s = view_session("earth", double(W) / H, View::Moons);
  s.set_direction(normalize(cross(bodies::position(moon, s.epoch) - s.body_position(), Vec3{0, 0, 1})));
  const Overlay ov = build_overlay(s, W, H, OverlayOptions{});
  const OverlayLabel* lm = label_of(ov, moon);
  ok = ok && lm && ov.pick(lm->x, lm->y) == moon && ov.pick(lm->x + 8, lm->y + 8) == moon && ov.pick(lm->x + 13, lm->y) != moon;
  const OverlayLabel* le = label_of(ov, bodies::find("earth"));
  ok = ok && le && ov.pick(le->x, le->y) == bodies::find("earth");
  report(ok, "picking", "front-most first, 12 px minimum, discs by their radius; the Moon marker and Earth's disc are found in the Moons view");
}

// A body picked by a click (any view) must end framed like the Planet view: the selected body's disc has the radius that view gives, reached by the
// ordinary view easing. The plain select() keeps the displayed distance (kept in radii at w = 0, in metres when blended), which left a clicked Moon tiny.
void test_select_framing() {
  const double a = 16.0 / 9;
  const int H = 1080;
  struct Case { const char* host; View view; const char* pick; };
  const Case cases[] = {{"earth", View::Moons, "moon"}, {"jupiter", View::Moons, "io"}, {"jupiter", View::Moons, "callisto"}, {"earth", View::System, "mars"},
                        {"earth", View::System, "moon"}, {"saturn", View::Planet, "titan"}, {"jupiter", View::System, "jupiter"}, {"earth", View::Planet, "sun"}};
  auto disc_px = [&](const Session& s) {  // the selected body's apparent radius in pixels
    const double d = norm(s.pose().rel + (s.focus_position() - s.body_position()));
    return std::tan(std::asin(std::min(1.0, s.current().radius / d))) / std::tan(0.5 * s.fov_deg * M_PI / 180) * 0.5 * H;
  };
  bool ok = true, old_small = false;
  double lo = 1e9, hi = 0, worst_old = 1e9;
  int n = 0;
  for (const Case& c : cases) {
    Session s = view_session(c.host, a, c.view);
    s.paused = true;
    s.set_aspect(a);
    const int pick = bodies::find(c.pick);
    Session o = s;  // the old behaviour, for the record
    o.select(pick);
    for (int i = 0; i < 1200; ++i) o.tick(1.0 / 1000.0);
    s.select_framed(pick);
    int frames = 0;
    while (s.transitioning() && frames < 5000) { s.tick(1.0 / 1000.0); ++frames; }
    for (int i = 0; i < 900; ++i) s.tick(1.0 / 1000.0);  // and the teleport settle
    const double want = std::tan(std::asin(s.current().radius / s.view_distance(View::Planet, a))) / std::tan(0.5 * s.fov_deg * M_PI / 180) * 0.5 * H;
    const double px = disc_px(s), po = disc_px(o);
    ++n;
    lo = std::min(lo, px / want); hi = std::max(hi, px / want);
    worst_old = std::min(worst_old, po / want);
    old_small = old_small || po < 0.5 * want;
    const bool good = s.body == pick && std::abs(px / want - 1) < 0.02 && s.current_view(a) == View::Planet && (c.view == View::Planet || (frames >= 990 && frames <= 1010));
    if (!good) std::printf("  debug %s from %s %s: disc %.1f px, Planet fit %.1f px (old select %.1f px), %d frames\n", c.pick, c.host, views::name(c.view), px, want, po, frames);
    ok = ok && good;
  }
  report(ok && old_small, "select by click frames the body", "%d clicks (Moon/Io/Callisto from Moons, Mars/Moon/Jupiter from the system view, Titan, the Sun): disc radius %.3f-%.3f of the Planet fit after one view easing; the old select() left a click as small as %.4f of it", n, lo, hi, worst_old);
}

// The closest approach is 1.2 radii (altitude 0.2 R): not 1.001, where the camera touched the surface. Literal numbers on purpose, so that the test does not
// follow the constant. Wheel, set_distance_radii, a hop's arrival and the push-out all respect it, for a planet, a moon, the Sun and a ringed planet.
void test_min_zoom() {
  bool ok = true;
  double worst_wheel = 1e9, worst_push = 1e9, worst_set = 1e9;
  for (const char* name : {"earth", "moon", "sun", "saturn", "io"}) {
    Session s = view_session(name, 16.0 / 9, View::Planet);
    s.orbit_turn_seconds = 0;
    for (int i = 0; i < 200; ++i) { s.wheel(5); s.tick(1.0 / 60.0); }  // far more notches than the range holds
    worst_wheel = std::min(worst_wheel, s.distance_radii());
    s.set_distance_radii(1.0);
    worst_set = std::min(worst_set, s.distance_radii());
    // the displayed camera is never closer than 1.2 R to the focus body, even with the pose inside it
    worst_push = std::min(worst_push, norm(s.pose().rel + (s.focus_position() - s.body_position())) / s.current().radius);
    ok = ok && s.distance_radii() >= 1.2 - 1e-9;
  }
  ok = ok && worst_wheel >= 1.2 - 1e-9 && worst_wheel <= 1.2 + 1e-9 && worst_set >= 1.2 - 1e-9 && worst_push >= 1.2 - 1e-9;
  // another body does not let the camera in either: focus the Moon with the Earth close by
  Session m = view_session("moon", 16.0 / 9, View::Planet);
  m.set_distance_radii(1.2);
  double closest = 1e9;
  for (const auto& b : bodies::catalogue()) closest = std::min(closest, norm(m.camera_position() - bodies::position(int(&b - &bodies::catalogue()[0]), m.epoch)) / b.radius);
  ok = ok && closest >= 1.2 - 1e-9;
  report(ok, "closest approach 1.2 radii", "wheel 200 notches in: %.4f R; set to 1.0: %.4f R; pose %.4f R; nearest body to the camera at the limit %.4f R", worst_wheel, worst_set, worst_push, closest);
}

void test_view_lines() {
  const int W = 2560, H = 1440;
  const double a = double(W) / H;
  const auto& cat = bodies::catalogue();
  int planets = 0;
  for (const auto& b : cat) planets += b.parent == 0;
  bool ok = true;
  auto count = [&](const Session& s, OrbitLines mode) { OverlayOptions o; o.show = mode; const Overlay ov = build_overlay(s, W, H, o); return std::pair{ov.lines_built, int(ov.lines.size())}; };
  const auto [n_pl, l_pl] = count(view_session("earth", a, View::Planet), OrbitLines::Auto);
  const auto [n_mo, l_mo] = count(view_session("earth", a, View::Moons), OrbitLines::Auto);
  const auto [n_sy, l_sy] = count(view_session("earth", a, View::System), OrbitLines::Auto);
  const auto [n_of, l_of] = count(view_session("earth", a, View::System), OrbitLines::Off);
  const auto [n_ju, l_ju] = count(view_session("jupiter", a, View::Moons), OrbitLines::Auto);
  ok = ok && n_pl == 0 && l_pl == 0 && n_mo == 1 && l_mo >= 1 && n_sy == planets && l_sy >= planets - 2 && n_of == 0 && l_of == 0 && n_ju == int(moons_of(bodies::find("jupiter")).size());
  // during a hop: none
  Session hp = view_session("earth", a, View::Planet);
  hp.start_hop(bodies::find("mars"));
  while (hp.mode == Mode::Align) hp.tick(0.05);
  const auto [n_hp, l_hp] = count(hp, OrbitLines::Auto);
  ok = ok && hp.mode == Mode::Trip && n_hp == 0 && l_hp == 0;
  // the zoom from 3 R to the system: the strength of each set changes by small steps (no popping)
  Session z = view_session("earth", a, View::Planet);
  const double d0 = z.view_distance(View::Planet, a), d1 = z.view_distance(View::System, a);
  double prev_m = 0, prev_s = 0, worst = 0;
  int seen_m = 0, seen_s = 0;
  for (int i = 0; i <= 600; ++i) {
    z.cam.distance = d0 * std::pow(d1 / d0, i / 600.0);
    z.cam.lat = 0.4;
    const Overlay ov = build_overlay(z, W, H, OverlayOptions{});
    double am = 0, as = 0;
    for (const OverlayLine& l : ov.lines) {
      const double al = double(l.rgba >> 24) / 255.0;
      if ((l.rgba & 0xFFFFFF) == 0xFFB060) am = std::max(am, al); else as = std::max(as, al);
    }
    if (i) worst = std::max({worst, std::abs(am - prev_m), std::abs(as - prev_s)});
    seen_m += am > 0.5; seen_s += as > 0.2;
    prev_m = am; prev_s = as;
  }
  ok = ok && worst < 0.1 && seen_m > 20 && seen_s > 20;
  report(ok, "orbit lines per view", "planet 0 built, Moons %d (Earth) / %d (Jupiter), system %d planets, off 0, hop 0; across the zoom the strength of a set moves at most %.3f per step (600 steps)", n_mo, n_ju, n_sy, worst);
}

// What if: the orbit lines (solid = scenario, dashed = reference) must be there at every zoom of the system view, 1 au to 150 au, whichever body is in focus
// and whichever body the experiment changes. Before: with Jupiter x100 the Galilean moons are flung out, the Moons view of Jupiter was fitted around
// them (22e12 m, further than the system view at 9.6e12 m), the views swapped places, and the planets' lines stayed off until ~100 au.
void test_whatif_lines_zoom() {
  const int W = 1600, H = 900;
  const double a = double(W) / H;
  struct Case { const char* focus; const char* host; double factor; };
  const Case cases[] = {{"earth", "jupiter", 100}, {"jupiter", "jupiter", 100}, {"neptune", "jupiter", 100}, {"saturn", "sun", 0.5}, {"jupiter", "io", 100}, {"pluto", "jupiter", 100}};
  bool ok = true, order = true;
  int worst_solid = 99, worst_dashed = 99, samples = 0;
  double worst_ratio = 0;
  std::string first_bad;
  for (const Case& c : cases) {
    Session s;
    s.body = bodies::find(c.focus);
    s.set_distance_radii(3);
    s.whatif_begin(bodies::find(c.host), c.factor, a);
    for (int i = 0; i < 120; ++i) s.tick(1.0 / 60);
    // the views stay in order of distance, whatever happened to the moons
    const views::Distances vd = view_distances(s, a);
    order = order && vd.planet < vd.system && (vd.moons <= 0 || (vd.planet < vd.moons && vd.moons < vd.system));
    if (vd.moons > 0) worst_ratio = std::max(worst_ratio, vd.moons / vd.system);
    for (int k = 0; k < 24; ++k) {
      const double d = bodies::kAu * std::pow(150.0, k / 23.0);  // 1 au ... 150 au
      s.cam.distance = d; s.cam.log_off = 0;
      const Overlay ov = build_overlay(s, W, H, OverlayOptions{});
      int solid = 0, dashed = 0;
      for (const OverlayLine& l : ov.lines) { (l.dashed ? dashed : solid) += 1; }
      // independent oracle: the planets whose conic (the N-body one for the solid line, the reference one for the dashed) has a point inside the window must have
      // a line drawn each (one fewer allowed for a conic that only grazes the window); a planet flung out of every bound orbit has none
      const orbitcam::Pose pose = s.body_pose();
      const kepler::State me = bodies::state(s.body, s.epoch);
      const double fov = s.fov_deg * M_PI / 180;
      int want_solid = 0, want_dashed = 0;
      for (int i = 1; i < int(bodies::catalogue().size()); ++i) {
        if (bodies::catalogue()[size_t(i)].parent != 0) continue;
        const auto gm_n = [&](int j) { return bodies::catalogue()[size_t(j)].gm * s.mass_scale[size_t(j)]; };
        const auto gm_r = [&](int j) { return bodies::catalogue()[size_t(j)].gm; };
        const orbit_conic::Conic nb = orbit_conic::for_planet(i, [&](int j) { return bodies::state(j, s.epoch); }, gm_n);
        const orbit_conic::Conic rf = orbit_conic::for_planet(i, [&](int j) { return bodies::reference_state(j, s.epoch); }, gm_r);
        for (int pass = 0; pass < 2; ++pass) {
          const orbit_conic::Conic& cn = pass ? rf : nb;
          if (!cn.valid || (pass == 0 && !nb.valid)) continue;
          bool in = false;
          for (int k = 0; k < 360 && !in; ++k) {
            double px, py;
            const Vec3 q = (nb.focus - me.r) + cn.shift + cn.shape.point(2 * M_PI * k / 360) - pose.rel;
            in = cam::project(pose.basis, q, fov, W, H, px, py) && px >= 0 && py >= 0 && px <= W && py <= H;
          }
          (pass ? want_dashed : want_solid) += in;
        }
      }
      if (s.system_w() >= 0.99) {
        ++samples;
        worst_solid = std::min(worst_solid, solid - want_solid); worst_dashed = std::min(worst_dashed, dashed - want_dashed);
        const bool here = solid >= want_solid - 1 && dashed >= want_dashed - 1 && (d < 60 * bodies::kAu || want_dashed >= 5);
        if (!here && first_bad.empty()) { char b[128]; std::snprintf(b, sizeof b, "%s focus, %s x%g, %.1f au: %d solid (%d in the window), %d dashed (%d)", c.focus, c.host, c.factor, d / bodies::kAu, solid, want_solid, dashed, want_dashed); first_bad = b; }
        ok = ok && here;
      }
    }
  }
  if (!first_bad.empty()) std::printf("  debug first missing: %s\n", first_bad.c_str());
  report(ok && order, "what-if lines at every zoom", "%d cases x 24 zooms 1-150 au (%d samples with the focus on the Sun): drawn minus expected, worst: solid %d, dashed %d; Moons view never beyond %.2f of the system view", int(sizeof cases / sizeof cases[0]), samples, worst_solid, worst_dashed, worst_ratio);
}

// The drawn planet lines do not wobble: two overlays half a day apart (one frame at 1 month/s), same camera, system view; line i of the second is
// compared with the polyline i of the first (the lines come out in the same order). Before the smoothed conic, Pluto's line (Charon's 6.4 d wobble) jumped
// by several px and Neptune's by a fraction of a pixel (Triton, and the Sun's reflex motion).
double line_to_polyline(const OverlayLine& a, const OverlayLine& ref) {
  double worst = 0;
  for (const OverlayPoint& p : a.pts) {
    if (!p.ok) continue;
    double best = 1e30;
    for (size_t k = 1; k < ref.pts.size(); ++k) {
      if (!ref.pts[k].ok || !ref.pts[k - 1].ok) continue;
      const double ax = ref.pts[k - 1].x, ay = ref.pts[k - 1].y, dx = ref.pts[k].x - ax, dy = ref.pts[k].y - ay, l2 = dx * dx + dy * dy;
      const double t = l2 > 0 ? std::clamp(((p.x - ax) * dx + (p.y - ay) * dy) / l2, 0.0, 1.0) : 0.0;
      best = std::min(best, std::hypot(p.x - (ax + t * dx), p.y - (ay + t * dy)));
    }
    if (best < 1e29) worst = std::max(worst, best);
  }
  return worst;
}

void test_line_stability() {
  const int W = 2560, H = 1440;
  const double a = double(W) / H;
  bool ok = true;
  double worst = 0, worst_pluto = 0;
  int compared = 0;
  for (const bool whatif : {false, true}) {
    Session s = view_session("earth", a, View::System);
    s.paused = true;
    s.orbit_turn_seconds = 0;
    if (whatif) { s.mass_scale[size_t(bodies::find("jupiter"))] = 5.0; s.set_whatif(true); }
    OverlayOptions opt;
    opt.dashes = false;
    for (int k = 0; k < 40; ++k) {
      const time::Epoch t0 = time::advance(time::from_calendar(2026, 6, 1, 0, 0, 0), 9.37 * 86400 * k);
      s.set_epoch(t0);
      if (whatif) s.restart_whatif();
      const Overlay o1 = build_overlay(s, W, H, opt);
      s.set_epoch(time::advance(t0, 0.5 * 86400));
      if (whatif) s.restart_whatif();
      const Overlay o2 = build_overlay(s, W, H, opt);
      if (o1.lines.size() != o2.lines.size()) { ok = false; continue; }
      for (size_t i = 0; i < o1.lines.size(); ++i) {
        if (whatif && !o1.lines[i].dashed) continue;  // the scenario's own osculating drift is real physics, not a wobble
        const double d = line_to_polyline(o2.lines[i], o1.lines[i]);
        worst = std::max(worst, d);
        if (i + 1 == o1.lines.size() || i + 2 == o1.lines.size()) worst_pluto = std::max(worst_pluto, d);  // the last planet drawn: Pluto
        ++compared;
      }
    }
  }
  ok = ok && compared > 600 && worst < 0.15;
  report(ok, "planet lines do not wobble", "system view 2560x1440, %d lines compared half a day apart (normal and what-if dashed): largest shift %.3f px, Pluto's %.3f px", compared, worst, worst_pluto);
}

// ---- the overlay cache -----------------------------------------------------------------------------------------------------------------------
bool same_overlay_point(const OverlayPoint& a, const OverlayPoint& b) { return a.x == b.x && a.y == b.y && a.ok == b.ok; }
bool same_overlay(const Overlay& a, const Overlay& b) {
  if (a.lines.size() != b.lines.size() || a.labels.size() != b.labels.size() || a.ghosts.size() != b.ghosts.size() || a.lines_built != b.lines_built) return false;
  for (size_t i = 0; i < a.lines.size(); ++i) {
    if (a.lines[i].rgba != b.lines[i].rgba || a.lines[i].dashed != b.lines[i].dashed || a.lines[i].pts.size() != b.lines[i].pts.size()) return false;
    for (size_t j = 0; j < a.lines[i].pts.size(); ++j) if (!same_overlay_point(a.lines[i].pts[j], b.lines[i].pts[j])) return false;
  }
  for (size_t i = 0; i < a.labels.size(); ++i) {
    const OverlayLabel &p = a.labels[i], &q = b.labels[i];
    if (p.x != q.x || p.y != q.y || p.radius_px != q.radius_px || p.text != q.text || p.body != q.body || p.marker != q.marker || p.show_text != q.show_text || p.dist != q.dist ||
        p.tx != q.tx || p.ty != q.ty || p.tw != q.tw || p.th != q.th) return false;
  }
  for (size_t i = 0; i < a.ghosts.size(); ++i)
    if (a.ghosts[i].x != b.ghosts[i].x || a.ghosts[i].y != b.ghosts[i].y || a.ghosts[i].body != b.ghosts[i].body || a.ghosts[i].rgba != b.ghosts[i].rgba) return false;
  return true;
}

void test_overlay_cache() {
  const int W = 2560, H = 1440;
  const double a = double(W) / H;
  bool ok = true;
  auto check = [&](bool c, const char* what) { if (!c) { ok = false; std::printf("  debug overlay cache: %s\n", what); } };
  OverlayOptions opt;
  // 1. the same inputs again: a hit, and the very overlay a fresh build gives (Jupiter, Moons view; Earth, system view; a what-if run)
  struct Scene { const char* name; View v; bool whatif; };
  for (const Scene& sc : {Scene{"jupiter", View::Moons, false}, Scene{"earth", View::System, false}, Scene{"jupiter", View::System, true}}) {
    Session s = view_session(sc.name, a, sc.v);
    if (sc.whatif) { s.mass_scale[size_t(s.body)] = 3.0; s.set_whatif(true); s.tick(1.0 / 60); }
    OverlayCache c;
    const Overlay first = c.get(s, W, H, opt);
    const long m0 = c.misses;
    const Overlay& again = c.get(s, W, H, opt);
    check(c.misses == m0 && c.hits == 1, "identical inputs must hit");
    check(same_overlay(again, build_overlay(s, W, H, opt)) && same_overlay(first, again), "cached output must equal a fresh build");
    check(first.lines_built > 0 && !first.labels.empty(), "the scene must have lines and labels");
    if (sc.whatif) s.set_whatif(false);
  }
  // 2. every input invalidates it, and the new overlay is the fresh build
  int n_inputs = 0;
  {
    Session base = view_session("jupiter", a, View::Moons);
    struct Change { const char* name; std::function<void(Session&, int&, int&, OverlayOptions&)> apply; };
    const std::vector<Change> changes = {
        {"window width", [](Session&, int& w, int&, OverlayOptions&) { w += 16; }},
        {"window height", [](Session&, int&, int& h, OverlayOptions&) { h += 16; }},
        {"options.show", [](Session&, int&, int&, OverlayOptions& o) { o.show = OrbitLines::Flags; }},
        {"options.moons", [](Session&, int&, int&, OverlayOptions& o) { o.moons = !o.moons; }},
        {"options.own", [](Session&, int&, int&, OverlayOptions& o) { o.own = !o.own; }},
        {"options.planets", [](Session&, int&, int&, OverlayOptions& o) { o.planets = !o.planets; }},
        {"options.labels", [](Session&, int&, int&, OverlayOptions& o) { o.labels = !o.labels; }},
        {"options.dashes", [](Session&, int&, int&, OverlayOptions& o) { o.dashes = !o.dashes; }},
        {"options.marker_px", [](Session&, int&, int&, OverlayOptions& o) { o.marker_px += 1; }},
        {"options.char_px (text width)", [](Session&, int&, int&, OverlayOptions& o) { o.char_px += 1; }},
        {"options.line_px (text height)", [](Session&, int&, int&, OverlayOptions& o) { o.line_px += 1; }},
        {"camera longitude", [](Session& s, int&, int&, OverlayOptions&) { s.cam.lon += 0.01; }},
        {"camera latitude", [](Session& s, int&, int&, OverlayOptions&) { s.cam.lat += 0.01; }},
        {"camera distance", [](Session& s, int&, int&, OverlayOptions&) { s.cam.distance *= 1.01; }},
        {"camera yaw", [](Session& s, int&, int&, OverlayOptions&) { s.cam.yaw += 0.01; }},
        {"camera pitch", [](Session& s, int&, int&, OverlayOptions&) { s.cam.pitch += 0.01; }},
        {"camera settle offset", [](Session& s, int&, int&, OverlayOptions&) { s.cam.log_off += 0.01; }},
        {"camera settle rotation", [](Session& s, int&, int&, OverlayOptions&) { s.cam.q_off = quat::Q{std::cos(0.005), 0, 0, std::sin(0.005)}; }},
        {"epoch", [](Session& s, int&, int&, OverlayOptions&) { s.epoch = time::advance(s.epoch, 3600.0); }},
        {"selection", [](Session& s, int&, int&, OverlayOptions&) { s.select(bodies::find("saturn")); }},
        {"field of view", [](Session& s, int&, int&, OverlayOptions&) { s.fov_deg += 1; }},
        {"bars (ui_inset)", [](Session& s, int&, int&, OverlayOptions&) { s.ui_inset = 0.1; }},
        {"light time", [](Session& s, int&, int&, OverlayOptions&) { s.light_time = !s.light_time; }},
        {"what-if on", [](Session& s, int&, int&, OverlayOptions&) { s.mass_scale[size_t(s.body)] = 2.0; s.set_whatif(true); }},
        {"hop pending", [](Session& s, int&, int&, OverlayOptions&) { s.start_hop(bodies::find("mars")); }},
    };
    for (const Change& ch : changes) {
      Session s = base;
      int w = W, h = H;
      OverlayOptions o = opt;
      OverlayCache c;
      c.get(s, w, h, o);
      c.get(s, w, h, o);
      const long m = c.misses;
      ch.apply(s, w, h, o);
      const Overlay& got = c.get(s, w, h, o);
      check(c.misses == m + 1, ch.name);
      check(same_overlay(got, build_overlay(s, w, h, o)), ch.name);
      s.set_whatif(false);
      ++n_inputs;
    }
    // what-if: the masses and a restart (a new run at the same epoch)
    Session s = base;
    s.mass_scale[size_t(s.body)] = 2.0; s.set_whatif(true);
    OverlayCache c;
    c.get(s, W, H, opt);
    s.mass_scale[size_t(s.body)] = 5.0;
    c.get(s, W, H, opt);
    check(c.misses == 2, "what-if masses");
    s.restart_whatif();
    c.get(s, W, H, opt);
    check(c.misses == 3, "what-if restart at the same epoch");
    s.set_whatif(false);
    // a hop in progress is never kept
    Session t = base;
    t.start_hop(bodies::find("mars"));
    for (int i = 0; i < 6000 && t.mode != Mode::Trip; ++i) t.tick(1.0 / 60);
    OverlayCache ct;
    ct.get(t, W, H, opt);
    const long mt = ct.misses;
    t.tick(1.0 / 60);
    ct.get(t, W, H, opt);
    check(ct.misses == mt + 1, "hop overlay is rebuilt every frame");
  }
  // 3. below the tolerance it stands, and it is then within kOverlayTolPx of a fresh build (labels, and every vertex of the fresh lines against the cached ones)
  double worst_px = 0;
  {
    Session s = view_session("jupiter", a, View::Moons);
    s.cam.lat = 0.3;
    OverlayCache c;
    const Overlay cached = c.get(s, W, H, opt);
    const double focal = cam::focal_px(s.fov_deg * M_PI / 180, H), ang = kOverlayTolPx / (12 * focal);
    long hits = 0;
    for (const double f : {0.0, 0.5, 0.95}) {
      Session t = s;
      t.cam.lon += f * ang; t.cam.lat -= f * ang; t.cam.yaw += f * ang;
      t.epoch = time::advance(t.epoch, f * kOverlayTolPx * 0.1 * t.cam.distance / (focal * 5e4));
      const Overlay& got = c.get(t, W, H, opt);
      hits = c.hits;
      const Overlay fresh = build_overlay(t, W, H, opt);
      for (const OverlayLabel& l : fresh.labels)
        for (const OverlayLabel& q : cached.labels) if (q.body == l.body) worst_px = std::max(worst_px, double(std::hypot(l.x - q.x, l.y - q.y)));
      for (const OverlayLine& fl : fresh.lines) {  // distance of each fresh vertex to the cached polylines of the same colour
        for (const OverlayPoint& p : fl.pts) {
          if (!p.ok) continue;
          double best = 1e9;
          for (const OverlayLine& cl : got.lines) {
            if (cl.rgba != fl.rgba) continue;
            for (size_t i = 1; i < cl.pts.size(); ++i) {
              if (!cl.pts[i - 1].ok || !cl.pts[i].ok) continue;
              const double ax = cl.pts[i - 1].x, ay = cl.pts[i - 1].y, bx = cl.pts[i].x, by = cl.pts[i].y, dx = bx - ax, dy = by - ay;
              const double u = std::clamp(((p.x - ax) * dx + (p.y - ay) * dy) / std::max(1e-12, dx * dx + dy * dy), 0.0, 1.0);
              best = std::min(best, std::hypot(p.x - (ax + u * dx), p.y - (ay + u * dy)));
            }
          }
          worst_px = std::max(worst_px, best);
        }
      }
    }
    check(hits == 3, "a change under the tolerance must hit");
    check(worst_px <= kOverlayTolPx * 1.5, "a cached overlay within the tolerance must stay within it of a fresh one");
  }
  // 4. cost: the same scene moving (every frame a miss) and still (every frame a hit)
  double miss_ms = 0, hit_ms = 0;
  {
    Session s = view_session("jupiter", a, View::Moons);
    s.cam.lat = 0.3;
    OverlayOptions full;
    full.show = OrbitLines::Flags; full.planets = true;  // moons and planets: the heaviest set
    OverlayCache c;
    c.get(s, W, H, full);
    const int n = 200;
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < n; ++i) { s.cam.lon = 0.1 + 0.01 * i; c.get(s, W, H, full); }
    miss_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / n;
    t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < n; ++i) c.get(s, W, H, full);
    hit_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / n;
    check(hit_ms < 0.05 * miss_ms, "a hit must cost a small fraction of a build");
  }
  std::printf("  info overlay cache: Jupiter, moons and planets at 2560x1440: build %.3f ms, hit %.5f ms; cached vs fresh within the tolerance: %.4f px (limit %.2f)\n", miss_ms, hit_ms, worst_px, kOverlayTolPx);
  report(ok, "overlay cache", "hits equal a fresh build; each of %d inputs, the what-if masses and restart invalidate it; a hop is never kept; under the tolerance it stands", n_inputs);
}

void test_view_overlay_speed() {
  const int W = 2560, H = 1440;
  const double a = double(W) / H;
  double worst = 0, planet = 0;
  for (const auto& [name, v] : {std::pair{"earth", View::Moons}, std::pair{"earth", View::System}, std::pair{"jupiter", View::Moons}, std::pair{"neptune", View::System}, std::pair{"sun", View::System}, std::pair{"earth", View::Planet}}) {
    Session s = view_session(name, a, v);
    s.cam.lat = 0.3;
    build_overlay(s, W, H, OverlayOptions{});  // warm
    const auto t0 = std::chrono::steady_clock::now();
    const int n = 20;
    for (int i = 0; i < n; ++i) { s.cam.lon = 0.1 * i; build_overlay(s, W, H, OverlayOptions{}); }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / n;
    if (v == View::Planet) planet = ms; else worst = std::max(worst, ms);
  }
  report(worst < 3.0 && planet < 1.0, "overlay cost", "build_overlay at 2560x1440 for every body: worst view %.3f ms (limit 3), planet view with no lines %.3f ms", worst, planet);
}

// ---- the UI: logic without a window, and the layout in a headless ImGui --------------------------------------------------------------------------
Session ui_session(const char* body = "earth") {
  Session s;
  s.body = bodies::find(body);
  s.set_distance_radii(3.0);
  return s;
}

void test_ui_logic() {
  bool ok = true;
  auto check = [&](bool c, const char* what) { if (!c) { std::printf("  debug ui: %s\n", what); ok = false; } };
  // Esc: popup (closes itself), explanation, date field, Travel card, Advanced, then quit
  {
    Session s = ui_session();
    UiState u;
    u.popup_open = u.explain_open = u.date_editing = u.travel_open = u.advanced = true;
    check(!ui_escape(u, s) && u.popup_open && u.explain_open, "a popup takes Esc first and leaves the rest alone");
    u.popup_open = false;
    check(!ui_escape(u, s) && !u.explain_open && u.date_editing, "explanation next");
    check(!ui_escape(u, s) && !u.date_editing && u.travel_open, "date field next");
    check(!ui_escape(u, s) && !u.travel_open && u.advanced, "Travel card next");
    check(!ui_escape(u, s) && !u.advanced, "Advanced last");
    check(ui_escape(u, s), "with nothing open Esc quits");
  }
  // Tab, H, Enter
  {
    Session s = ui_session();
    UiState u;
    ui_tab(u); check(u.advanced, "Tab opens Advanced"); ui_tab(u); check(!u.advanced, "Tab closes it");
    check(!ui_key_enter(u, s) && s.mode == Mode::Orbit, "Enter does nothing without the card");
    ui_key_h(u, s);
    check(u.travel_open && u.dest >= 0 && u.dest != s.body, "H opens the Travel card with a valid destination");
    ui_key_h(u, s); check(!u.travel_open, "H again closes it");
    ui_key_h(u, s);
    u.dest = bodies::find("mars");
    check(ui_key_enter(u, s) && s.mode == Mode::Align && s.trip_to == bodies::find("mars") && !u.travel_open, "Enter starts the trip to the chosen destination and closes the card");
    ui_key_h(u, s); check(!u.travel_open, "H is ignored during a hop");
    s.abort_hop();
    // from the destination being the body itself, the default moves on
    u.dest = s.body; ui_update(u, s, 0.016); check(u.dest != s.body, "the destination is never the current body");
  }
  // the explanation: once per hop, then only behind "?"
  {
    Session s = ui_session();
    UiState u;
    ui_update(u, s, 0.016);
    check(!u.explain_open, "closed before any hop");
    check(ui_start_trip(u, s), "trip starts");
    ui_update(u, s, 0.016);
    check(u.explain_open, "opens when the hop begins");
    ui_escape(u, s);
    for (int i = 0; i < 50; ++i) { s.tick(1.0 / 60); ui_update(u, s, 1.0 / 60); }
    check(!u.explain_open, "stays closed after the user closed it (not shown twice in one hop)");
    s.abort_hop();
    ui_update(u, s, 0.016);
    check(!u.explain_open, "closed when back in orbit");
    check(ui_start_trip(u, s), "second trip starts");
    ui_update(u, s, 0.016);
    check(u.explain_open, "opens again for the second hop");
    for (int i = 0; i < 120; ++i) ui_update(u, s, 1.0);
    check(u.explain_open, "stays open until the user closes it (no timer)");
    ui_escape(u, s);
    check(!u.explain_open, "closed by the user");
    for (int i = 0; i < 60; ++i) ui_update(u, s, 1.0);
    ui_toggle_explain(u, s);
    check(u.explain_open, "the ? button brings it back");
    for (int i = 0; i < 120; ++i) ui_update(u, s, 1.0);
    check(u.explain_open, "and it stays, however long the trip has run");
    ui_toggle_explain(u, s);
    check(!u.explain_open, "the ? button toggles it off again");
    s.abort_hop();
    ui_update(u, s, 0.016);
    ui_toggle_explain(u, s);
    check(!u.explain_open, "no explanation outside a trip");
  }
  // the key legend lists every key the window loop reads, and says what Enter does in both places
  {
    const auto& kl = key_legend();
    auto has = [&](const char* key) { for (const KeyHelp& k : kl) if (std::string(k.key) == key && std::string(k.effect).size() > 10) return true; return false; };
    check(has("Esc") && has("Tab") && has("H") && has("Enter") && has("F") && has("Space") && has("1 2 3") && has("Left / Right") && has("F12"), "every key has a legend entry");
    std::string enter;
    for (const KeyHelp& k : kl) if (std::string(k.key) == "Enter") enter = k.effect;
    check(enter.find("Travel") != std::string::npos && enter.find("date") != std::string::npos && enter.find("never starts a trip") != std::string::npos, "Enter's legend names both jobs");
  }
  // the hint goes at the first drag
  { UiState u; check(u.hint_visible, "hint visible at first"); ui_on_drag(u); check(!u.hint_visible, "first drag dismisses it"); }
  // the numbers: trip times against the closed forms
  {
    Session s = ui_session();
    const int jup = bodies::find("jupiter");
    for (const double beta : {0.99, 0.9999}) {
      const Session::TripEstimate e = s.trip_estimate(jup, beta);
      const double eta = std::atanh(beta), ta = 10.0;  // the ramps are 10 s of ship time unless the trip is too short for them
      auto ramp = [&](double (*f)(double)) { double a = 0; const int n = 20000; for (int i = 0; i < n; ++i) { const double x = (i + 0.5) / n; a += f(eta * x * x * x * (x * (6 * x - 15) + 10)); } return a * ta / n; };
      const double Ix = ramp([](double v) { return std::sinh(v); }), It = ramp([](double v) { return std::cosh(v); });
      const double tau_c = (e.distance / trip::kC - 2 * Ix) / std::sinh(eta);
      // the distance is where the target will be when we arrive, minus the arrival sphere: check the intercept itself
      const Vec3 st = s.body_position(), tgt = bodies::position(jup, time::advance(s.epoch, e.home_s));
      const double d_geo = norm(tgt - st);
      const double r_arr = views::kPlanetRadii * bodies::catalogue()[size_t(jup)].radius;
      ok = ok && e.ok && std::abs(e.ship_s / (2 * ta + tau_c) - 1) < 1e-6 && std::abs(e.home_s / (2 * It + std::cosh(eta) * tau_c) - 1) < 1e-6 && std::abs(e.distance - (d_geo - r_arr)) < 0.02 * r_arr + 1e6;
      check(e.ship_s < e.home_s && e.home_s > e.distance / trip::kC, "ship clock slower than home, and no faster than light");
      std::printf("  info ui: Earth -> Jupiter at %s: %.3f au, %.1f s on board, %.1f s at home (closed form %.1f / %.1f)\n", speed_text(beta).c_str(), e.distance / bodies::kAu, e.ship_s, e.home_s, 2 * ta + tau_c, 2 * It + std::cosh(eta) * tau_c);
    }
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 20; ++i) s.trip_estimate(jup, 0.9999);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 20;
    check(ms < 5.0, "the estimate is cheap enough to refresh on every slider move");
    std::printf("  info ui: trip estimate %.3f ms\n", ms);
  }
  // aberration note and the readable texts
  {
    const AberrationNote n = aberration_note(0.9999);
    check(std::abs(n.angle_deg - 3.0) < 0.05 && n.detail.find("3.0\xC2\xB0") != std::string::npos && n.headline.find("99.99 % of light speed") != std::string::npos, "0.9999: a direction 150 deg from the heading appears at 3.0 deg");
    check(speed_text(0.9999) == "99.99 % of light speed" && speed_text(0.99) == "99 % of light speed" && speed_text(0.999) == "99.9 % of light speed" && speed_text(0.9) == "90 % of light speed", "speed text");
    check(duration_text(30) == "30 s" && duration_text(150) == "2.5 min" && duration_text(7200) == "2 hours" && duration_text(86400.0 * 1000) == "2.7 years" && duration_text(86400.0 * 400) == "400 days", "duration text");
    check(rate_text(1, false) == "Real time" && rate_text(86400, false) == "1 day per second" && rate_text(3600, false) == "1 hour per second" && rate_text(2629800, false) == "1 month per second" && rate_text(1, true) == "Paused", "rate text");
    check(display_name("earth") == "Earth" && display_name("sun") == "Sun", "proper-cased names");
  }
  // in the system view moons have no markers or labels, unless selected; the Moons view still shows them
  {
    const int W = 1600, H = 900;
    Session s = ui_session();
    s.go_to(views::View::System, double(W) / H, true);
    const Overlay o = build_overlay(s, W, H, OverlayOptions{});
    bool moon = false;
    for (const OverlayLabel& l : o.labels) moon = moon || bodies::catalogue()[size_t(l.body)].parent > 0;
    check(!moon, "no moon markers or labels in the system view");
    Session m = ui_session();
    m.go_to(views::View::Moons, double(W) / H, true);
    bool seen = false;
    for (const OverlayLabel& l : build_overlay(m, W, H, OverlayOptions{}).labels) seen = seen || l.body == bodies::find("moon");
    check(seen, "the Moons view still has the Moon");
    Session sel = ui_session("moon");
    sel.go_to(views::View::System, double(W) / H, true);
    bool own = false;
    for (const OverlayLabel& l : build_overlay(sel, W, H, OverlayOptions{}).labels) own = own || (l.body == sel.body && l.show_text);
    check(own, "a selected moon is labelled in the system view");
  }
  report(ok, "ui logic", "Esc order, Tab, H, Enter, explanation once per hop, hint, trip numbers vs closed forms, aberration 0.9999 -> 3.0 deg, system view without moon labels");
}

// Session at a point of a hop, for the layout checks
Session ui_hop_session() {
  Session s = ui_session();
  s.start_hop(bodies::find("jupiter"));
  for (int i = 0; i < 6000 && s.mode != Mode::Trip; ++i) s.tick(1.0 / 60);
  s.trip_tau = 0.35 * s.plan.prof.total_tau();
  s.tick(1.0 / 60);
  return s;
}

void test_ui_layout() {
  struct Size { float w, h, scale; };
  const Size sizes[] = {{1280, 720, 1}, {2560, 1440, 1}, {800, 1200, 1}, {3840, 2160, 2}, {640, 480, 1}};
  bool ok = true;
  int frames = 0;
  std::string first;
  for (const Size& z : sizes) {
    for (int scene = 0; scene < 8; ++scene) {
      Session s = scene == 7 ? ui_session() : scene >= 5 ? ui_hop_session() : ui_session(scene == 4 ? "mercury" : "earth");
      if (scene == 7) { s.set_distance_radii(20.0); s.start_hop(bodies::find("mars")); }
      UiState u;
      u.hint_visible = scene != 1;
      u.advanced = scene == 1 || scene == 3 || scene == 6;
      u.travel_open = scene == 2 || scene == 3;
      u.explain_open = scene == 6;
      s.rate = scene == 4 ? 2629800 : 1;
      s.notice = scene == 4 ? "date clamped to the end of the ephemeris" : "";
      UiHeadless h;
      for (int f = 0; f < 4; ++f) h.frame(u, s, z.w, z.h, z.scale);
      ++frames;
      const std::string why = ui_check_layout(u, z.w, z.h);
      if (!why.empty() && first.empty()) { first = why + " (scene " + std::to_string(scene) + " at " + std::to_string(int(z.w)) + "x" + std::to_string(int(z.h)) + ")"; }
      ok = ok && why.empty() && !u.items.empty();
      // Advanced stays reachable while a hop card (and its explanation) is open, even at 640x480: the explanation gives way to it
      if (scene == 6) {
        bool has = false;
        for (const UiRect& r : u.wins) has = has || r.name == "advanced";
        if (!has && first.empty()) first = "Advanced hidden (scene " + std::to_string(scene) + " at " + std::to_string(int(z.w)) + "x" + std::to_string(int(z.h)) + ")";
        ok = ok && has;
      }
    }
  }
  if (!first.empty()) std::printf("  debug ui layout: %s\n", first.c_str());
  auto chk = [&](bool c, const char* what) { if (!c) { std::printf("  debug ui layout: %s\n", what); ok = false; } };
  // reopening the explanation on a tiny window with Advanced open: the explanation wins (it was just asked for) and Advanced gives way; asking for Advanced again reverses it
  {
    Session s = ui_hop_session();
    UiState u;
    u.hop_seen = s.hop_count;
    u.advanced = true;
    UiHeadless h;
    for (int f = 0; f < 3; ++f) h.frame(u, s, 640, 480);
    chk(!u.explain_open && u.advanced, "tiny window: Advanced open, explanation closed");
    ui_toggle_explain(u, s);
    for (int f = 0; f < 3; ++f) h.frame(u, s, 640, 480);
    chk(u.explain_open && !u.advanced, "tiny window: the ? brings the explanation back and Advanced gives way");
    ui_tab(u);
    for (int f = 0; f < 3; ++f) h.frame(u, s, 640, 480);
    chk(!u.explain_open && u.advanced, "tiny window: Tab then wins");
  }
  {  // the checker itself must be able to fail: an item off the display, two items on top of each other, two windows overlapping
    UiState bad;
    bad.wins = {{"a", 0, 0, 0, 100, 100}, {"b", 1, 50, 50, 150, 150}};
    bad.items = {{"x", 0, 10, 10, 60, 40}};
    const bool w_overlap = !ui_check_layout(bad, 400, 400).empty();
    bad.wins.pop_back();
    bad.items.push_back({"y", 0, 50, 20, 90, 50});
    const bool i_overlap = !ui_check_layout(bad, 400, 400).empty();
    bad.items.pop_back();
    bad.items.push_back({"z", 0, 50, 60, 120, 90});
    const bool off = !ui_check_layout(bad, 100, 100).empty();
    ok = ok && w_overlap && i_overlap && off && ui_check_layout(bad, 400, 400).find("sticks out") != std::string::npos;
  }
  report(ok, "ui layout", "%d states (bars, Travel card, Advanced, hop card with the explanation) at 1280x720, 2560x1440, 800x1200, 3840x2160 x2, 640x480: nothing leaves the display, nothing overlaps", frames);

  // input capture: over a bar or panel the camera must not see the pointer; elsewhere it does
  bool cap = true;
  for (const Size& z : sizes) {
    Session s = ui_session();
    UiState u;
    u.advanced = true;
    UiHeadless h;
    for (int f = 0; f < 3; ++f) h.frame(u, s, z.w, z.h, z.scale);
    const UiRect& bottom = u.wins[1];
    for (const UiRect& w : u.wins) {
      if (w.name == "hint") continue;  // the hint pill takes no input by design
      const float cx = 0.5f * (w.x0 + w.x1), cy = 0.5f * (w.y0 + w.y1);
      h.frame(u, s, z.w, z.h, z.scale, cx, cy);
      h.frame(u, s, z.w, z.h, z.scale, cx, cy);
      cap = cap && h.want_mouse && ui_covers(u, cx, cy);
    }
    (void)bottom;
    // the middle of the window, where the planet is: nothing of the UI (Info keeps to the left 30 %, Advanced to the right)
    const float mx = 0.4f * z.w, my = 0.5f * z.h;
    h.frame(u, s, z.w, z.h, z.scale, mx, my);
    h.frame(u, s, z.w, z.h, z.scale, mx, my);
    cap = cap && !h.want_mouse && !ui_covers(u, mx, my);
  }
  report(cap, "ui blocks camera", "pointer over any bar or panel at 5 sizes: ImGui captures it and ui_covers agrees; over the open scene neither does");
}

// ---- fixes after the first review: key edges, popups, the hint, notices, tooltips, fits that leave room for the bars, today's date ---------------------
void test_ui_fixes() {
  bool ok = true;
  auto check = [&](bool c, const char* what) { if (!c) { std::printf("  debug ui fix: %s\n", what); ok = false; } };
  // 1. a key held while a text field has the keyboard must not fire when the field closes (Enter committing a date must not start a trip)
  {
    Session s;
    UiState u;
    u.travel_open = true; u.dest = bodies::find("mars");
    UiKeys k;
    k.enter = true;
    ui_keys(u, s, k, true, 16.0 / 9);   // Enter pressed in the date field
    ui_keys(u, s, k, false, 16.0 / 9);  // the field closed, Enter still held
    check(s.mode == Mode::Orbit, "Enter held across the closing of a text field started a trip");
    k.enter = false; ui_keys(u, s, k, false, 16.0 / 9);
    k.enter = true; ui_keys(u, s, k, false, 16.0 / 9);
    check(s.mode == Mode::Align, "a fresh Enter press starts it");
  }
  // 2. nothing fires while a popup is open (Esc still does its job)
  {
    Session s;
    UiState u;
    u.popup_open = true;
    UiKeys k;
    k.tab = k.h = k.space = k.k3 = k.right = true;
    const int body = s.body;
    ui_keys(u, s, k, false, 16.0 / 9);
    check(!u.advanced && !u.travel_open && !s.paused && s.body == body, "a shortcut fired under an open popup");
    UiKeys none; ui_keys(u, s, none, false, 16.0 / 9);
    u.popup_open = false;
    ui_keys(u, s, k, false, 16.0 / 9);
    check(u.advanced && u.travel_open && s.paused && s.body != body, "the shortcuts work without a popup");
    u.popup_open = true;
    UiKeys esc; esc.esc = true;
    check(!ui_keys(u, s, esc, false, 16.0 / 9) && u.popup_open, "Esc under a popup is left to the popup, not quit");
  }
  // 3. the hint pill is not UI: the pointer goes through it, and any use of the scene dismisses it
  {
    Session s;
    UiState u;
    UiHeadless h;
    for (int f = 0; f < 3; ++f) h.frame(u, s, 1280, 720);
    const UiRect* pill = nullptr;
    for (const UiRect& w : u.wins) if (w.name == "hint") pill = &w;
    check(pill != nullptr, "the hint is shown at first");
    if (pill) {
      const float cx = 0.5f * (pill->x0 + pill->x1), cy = 0.5f * (pill->y0 + pill->y1);
      h.frame(u, s, 1280, 720, 1, cx, cy); h.frame(u, s, 1280, 720, 1, cx, cy);
      check(!h.want_mouse && !ui_covers(u, cx, cy), "the pointer over the hint pill reached the UI");
    }
    ui_on_drag(u);  // what the loop calls for a left drag, right drag, wheel or click on the scene
    h.frame(u, s, 1280, 720);
    bool still = false;
    for (const UiRect& w : u.wins) still = still || w.name == "hint";
    check(!still, "the hint is gone after the first use of the scene");
  }
  // 4. a notice never replaces the rate readout and cannot stay stuck
  {
    Session s;
    s.set_epoch(bodies::ephemeris()->end());
    s.set_epoch(time::advance(bodies::ephemeris()->end(), 86400.0));
    check(!s.notice.empty(), "past the end: a notice");
    s.set_epoch(time::from_calendar(2030, 1, 1, 0, 0, 0));
    check(s.notice.empty(), "a good date clears it");
    s.set_epoch(bodies::ephemeris()->end());
    s.tick(0.1);
    check(!s.notice.empty(), "running into the end: the notice stands while time is clamped");
    s.paused = true; s.tick(0.1);
    check(s.notice.empty(), "paused at the end: it goes");
    s.paused = false; s.set_epoch(time::from_calendar(2030, 1, 1, 0, 0, 0));
    s.notice = "stale";
    s.start_hop(bodies::find("mars"));
    for (int i = 0; i < 30; ++i) s.tick(1.0 / 60);
    s.abort_hop();
    s.tick(1.0 / 60);
    check(s.notice.empty(), "after a hop is aborted the notice does not survive the next tick");
    // the bottom bar keeps showing the rate while the notice has its own pill
    s.notice = "date clamped to the end of the ephemeris";
    UiState u; u.hint_visible = false;
    UiHeadless h;
    for (int f = 0; f < 3; ++f) h.frame(u, s, 1280, 720);
    bool pill = false, rate = false;
    for (const UiRect& w : u.wins) pill = pill || w.name == "hint";
    for (const UiRect& r : u.items) rate = rate || r.name == "rate";
    check(pill && rate, "a notice shows in its own pill and the rate readout stays");
  }
  // 5. the trip numbers change in the same frame as the body
  {
    Session s;
    UiState u; u.travel_open = true; u.dest = bodies::find("jupiter");
    UiHeadless h;
    for (int f = 0; f < 3; ++f) h.frame(u, s, 1280, 720);
    const double before = u.est.distance;
    s.select(bodies::find("mars"));
    h.frame(u, s, 1280, 720);
    check(u.est_body == s.body && std::abs(u.est.distance - before) > 1e9, "the estimate did not follow the body in the same frame");
  }
  // 6. every control has a tooltip
  {
    int n = 0, missing = 0;
    std::string first;
    for (int scene = 0; scene < 9; ++scene) {
      Session s = scene >= 5 && scene < 7 ? ui_hop_session() : Session();
      if (scene == 8) { s.set_distance_radii(20.0); s.start_hop(bodies::find("mars")); }
      UiState u;
      u.hint_visible = scene == 0;
      u.advanced = scene == 1 || scene == 7 || scene == 6;
      u.travel_open = scene == 2;
      u.whatif_open = scene == 3;
      u.explain_open = scene == 6;
      if (scene == 4) s.whatif_begin(bodies::find("io"), 100, 16.0 / 9);
      if (scene == 7) { u.date_editing = true; u.date_focus = true; }
      UiHeadless h;
      for (int f = 0; f < 3; ++f) h.frame(u, s, 1280, 720);
      for (const UiControl& c : u.controls) { ++n; if (!c.tip) { ++missing; if (first.empty()) first = c.name + " (scene " + std::to_string(scene) + ")"; } }
    }
    if (!first.empty()) std::printf("  debug ui fix: control without a tooltip: %s\n", first.c_str());
    check(missing == 0 && n > 60, "every control has a tooltip");
    std::printf("  info ui: %d controls enumerated over 9 states, %d without a tooltip\n", n, missing);
  }
  // 7. the views fit into the free area between the bars
  {
    const int W = 1600, H = 900;
    const double a = double(W) / H;
    for (const double inset : {0.0, 0.07, 0.12}) {
      Session s;
      s.ui_inset = inset;
      s.go_to(views::View::Planet, a, true);
      const double fov = s.fov_deg * M_PI / 180, rad = std::asin(s.current().radius / s.cam.distance);
      const double half_px = cam::focal_px(fov, H) * std::tan(rad), free_half = 0.5 * H * (1 - 2 * inset);
      check(s.cam.distance >= 3.0 * s.current().radius - 1 && (inset == 0 || (half_px <= free_half / 1.06 * 1.0001 && half_px >= free_half / 1.06 * 0.98)), "the globe fits the free height with 6 % air");
      // Moons view of Jupiter and the system view: every orbit point stays between the bars
      for (const views::View v : {views::View::Moons, views::View::System}) {
        Session m;
        m.body = bodies::find("jupiter");
        m.set_distance_radii(3.0);
        m.ui_inset = inset;
        m.go_to(v, a, true);
        double worst_top = 1e9, worst_bottom = 1e9;
        const auto& cat = bodies::catalogue();
        for (int lonk = 0; lonk < 24; ++lonk) {
          m.cam.lon = lonk * 2 * M_PI / 24;
          const orbitcam::Pose pose = m.pose();
          const Vec3 cp = m.focus_position() + pose.rel;
          for (int i = 1; i < int(cat.size()); ++i) {
            const bool want = v == views::View::Moons ? cat[size_t(i)].parent == m.body : i == bodies::find("neptune");
            if (!want) continue;
            const int c = cat[size_t(i)].parent;
            const kepler::State st = bodies::state(i, m.epoch), cs = bodies::state(c, m.epoch);
            const kepler::OrbitShape sh = kepler::orbit_shape(st.r - cs.r, st.v - cs.v, cat[size_t(c)].gm + cat[size_t(i)].gm);
            for (int k = 0; k < 90; ++k) {
              double px, py;
              if (!cam::project(pose.basis, cs.r + sh.point(2 * M_PI * k / 90) - cp, fov, W, H, px, py)) continue;
              worst_top = std::min(worst_top, py); worst_bottom = std::min(worst_bottom, H - py);
            }
          }
        }
        check(worst_top >= inset * H - 1.0 && worst_bottom >= inset * H - 1.0, "orbits stay between the bars");
      }
    }
  }
  // 8. today's date, clamped by the ephemeris
  {
    Session s;
    s.set_epoch(current_utc_epoch());
    const auto c = time::to_calendar(current_utc_epoch());
    check(c.year >= 2026 && c.year < 2100, "the system clock reads as a plausible date");
    check(time::diff(s.epoch, bodies::ephemeris()->begin()) >= 0 && time::diff(bodies::ephemeris()->end(), s.epoch) >= 0, "the session date is inside the ephemeris");
  }
  report(ok, "ui fixes", "Enter held across a text field, shortcuts under a popup, hint pill transparent to input, notices, estimate in the same frame, tooltips on every control, fits between the bars, today's date");
}

// ---- the Info panel: texts and placement ------------------------------------------------------------------------------------------------------
void test_info_panel() {
  bool ok = true;
  auto check = [&](bool c, const std::string& what) { if (!c) { std::printf("  debug info: %s\n", what.c_str()); ok = false; } };
  const auto& cat = bodies::catalogue();
  auto ascii = [](std::string_view t) { for (const char c : t) if (c < 0x20 || c > 0x7E) return false; return true; };
  int facts = 0;
  for (size_t i = 0; i < cat.size(); ++i) {
    const std::string nm(cat[i].name);
    const BodyFacts* f = body_facts(cat[i].name);
    check(f != nullptr, "no entry for " + nm);
    if (!f) continue;
    const int n = body_fact_count(*f);
    check(n >= 2 && n <= 4, nm + ": 2 to 4 facts");
    facts += n;
    for (const auto& t : f->fact) check(ascii(t) && (t.empty() || t.size() > 20), nm + ": fact text");
    check(f->data_note.size() > 40 && ascii(f->data_note), nm + ": data note present and ASCII (the embedded font is a Latin subset)");
    const std::string num = body_numbers(int(i));
    check(num.find("Radius") != std::string::npos && num.find("Mass") != std::string::npos && num.find("One turn") != std::string::npos && ascii(num), nm + ": numbers line " + num);
  }
  check(kBodyFacts.size() == cat.size(), "one entry per catalogue body, no extras");
  // the numbers come from the catalogue: Earth turns in 23.9 hours, Venus and Triton and Uranus backwards, the Moon in 27.3 days
  check(body_numbers(bodies::find("earth")).find("23.9 hours") != std::string::npos, "Earth day");
  check(body_numbers(bodies::find("venus")).find("243.0 days (backwards)") != std::string::npos, "Venus retrograde: " + body_numbers(bodies::find("venus")));
  check(body_numbers(bodies::find("moon")).find("27.3 days") != std::string::npos, "Moon turn");
  check(body_numbers(bodies::find("earth")).find("Radius 6371 km") != std::string::npos && body_numbers(bodies::find("earth")).find("5.97 x 10^24 kg") != std::string::npos, "Earth radius and mass");
  // the honest notes the owner asked for are really there
  auto note = [&](const char* b) { return std::string(body_facts(b)->data_note); };
  check(note("pluto").find("one hemisphere") != std::string::npos && note("charon").find("one hemisphere") != std::string::npos && note("triton").find("Voyager 2") != std::string::npos, "hemisphere caveats");
  check(note("venus").find("cloud tops") != std::string::npos && note("titan").find("938 nm") != std::string::npos && note("uranus").find("artistic") != std::string::npos, "Venus, Titan, Uranus notes");
  // placement
  struct Size { float w, h; };
  int frames = 0;
  std::string first;
  for (const Size z : {Size{1280, 720}, Size{1920, 1080}, Size{2560, 1440}, Size{800, 1200}, Size{640, 480}}) {
    for (int scene = 0; scene < 6; ++scene) {
      for (size_t b = 0; b < cat.size(); b += (scene == 0 ? 1 : 5)) {
        Session s = ui_session(std::string(cat[b].name).c_str());
        UiState u;
        u.hint_visible = false;
        u.advanced = scene == 1 || scene == 5;
        u.travel_open = scene == 2;
        u.whatif_open = scene == 3;
        if (scene == 4) s.whatif_begin(bodies::find("io"), 100, double(z.w) / z.h);
        if (scene == 5) { u.info_init = true; u.info_collapsed = false; }  // asked open even on a small window: it must still never overlap
        UiHeadless h;
        for (int f = 0; f < 3; ++f) h.frame(u, s, z.w, z.h);
        ++frames;
        const std::string why = ui_check_layout(u, z.w, z.h);
        if (!why.empty() && first.empty()) first = why + " (scene " + std::to_string(scene) + " " + std::string(cat[b].name) + " at " + std::to_string(int(z.w)) + "x" + std::to_string(int(z.h)) + ")";
        ok = ok && why.empty();
        bool title = false, pill = false;
        float x1 = 0;
        for (const UiRect& r : u.items) { title = title || r.name == "info_title"; pill = pill || r.name == "info_open"; }
        for (const UiRect& w : u.wins) if (w.name == "info") x1 = w.x1;
        if (scene == 0 && z.w >= 1280) { check(title && x1 <= 0.3f * z.w + 1, "open by default and clear of the middle at " + std::to_string(int(z.w))); }
        if (scene == 0 && z.w < 1000) check(pill && !title, "starts collapsed on a narrow window");
      }
    }
  }
  if (!first.empty()) std::printf("  debug info layout: %s\n", first.c_str());
  check(first.empty(), "layout: " + first);
  {  // the collapsed state is kept: close it, change body, still collapsed; reopen
    Session s = ui_session();
    UiState u;
    UiHeadless h;
    for (int f = 0; f < 3; ++f) h.frame(u, s, 1600, 900);
    check(!u.info_collapsed, "open at first");
    u.info_collapsed = true;
    s.select(bodies::find("mars"));
    for (int f = 0; f < 3; ++f) h.frame(u, s, 1600, 900);
    bool pill = false, title = false;
    for (const UiRect& r : u.items) { pill = pill || r.name == "info_open"; title = title || r.name == "info_title"; }
    check(u.info_collapsed && pill && !title, "collapsed state survives a body change");
  }
  report(ok, "info panel", "%d facts for %zu bodies (2-4 each, ASCII, data note, numbers from the catalogue), %d layouts (5 sizes, Advanced / Travel / What if / experiment): open by default, collapsible, never overlapping", facts, cat.size(), frames);
}

// ---- what if ----------------------------------------------------------------------------------------------------------------------------------
void test_whatif() {
  bool ok = true;
  auto check = [&](bool c, const char* what) { if (!c) { std::printf("  debug whatif: %s\n", what); ok = false; } };
  const double aspect = 16.0 / 9;
  const int jup = bodies::find("jupiter"), sun = 0, io = bodies::find("io"), earth = bodies::find("earth");
  auto run = [](Session& s, double seconds) { for (int i = 0; i < int(seconds * 60); ++i) s.tick(1.0 / 60); };
  // start: masses applied, the right view and step (a moon, Io: the Moons view of Jupiter at 1 day/s; Jupiter and the Sun: the system view at 1 month/s)
  for (const int b : {jup, io, sun}) {
    Session s;
    const double f = b == sun ? 0.5 : b == io ? 100.0 : 100.0;
    check(s.whatif_begin(b, f, aspect).empty(), "begin");
    run(s, 2.0);
    const bool moons = b == io;
    check(s.whatif() && s.experiment && s.mass_scale[size_t(b)] == f, "masses applied");
    check(s.current_view(aspect) == (moons ? views::View::Moons : views::View::System), "view");
    check(s.rate == (moons ? 86400.0 : 2629800.0), "rate");
    check(moons ? s.body == jup : s.body == earth, "a moon's experiment shows its planet, the others stay where they are");
    check(!s.paused && s.whatif_restarts == 0, "running");
  }
  // Back to reality: masses, epoch, rate, pause, body and view exactly as before
  {
    Session s;
    s.body = earth; s.set_distance_radii(3.0);
    s.rate = 3600; s.paused = true;
    s.set_epoch(time::from_calendar(2028, 3, 9, 7, 5, 11));
    const time::Epoch e0 = s.epoch;
    const views::View v0 = s.current_view(aspect);
    s.whatif_begin(io, 100, aspect);
    run(s, 3.0);
    s.whatif_end(aspect);
    run(s, 2.0);
    check(!s.experiment && !s.whatif(), "ended");
    bool ones = true;
    for (const double m : s.mass_scale) ones = ones && m == 1.0;
    check(ones, "masses restored");
    check(s.rate == 3600 && s.paused && s.body == earth && s.current_view(aspect) == v0, "rate, pause, body and view restored");
    // paused all along after the restore, so the date is exactly the one before
    check(time::diff(s.epoch, e0) == 0.0, "epoch restored exactly");
  }
  // lines and positions: solid through the N-body positions, dashed through the reference ones, hollow markers on the dashed line
  {
    const int W = 1600, H = 900;
    Session s;
    s.whatif_begin(io, 100, double(W) / H);
    run(s, 8.0);
    s.cam.lat = 0.5;
    OverlayOptions opt;
    opt.dashes = false;
    const Overlay ov = build_overlay(s, W, H, opt);
    double worst_solid = 0, worst_ghost = 0, worst_ghost_pos = 0;
    int solid = 0, ghosts = 0;
    for (const OverlayLabel& l : ov.labels) {
      const auto& cat = bodies::catalogue();
      if (l.body < 0 || cat[size_t(l.body)].parent != jup || l.x < 0 || l.y < 0 || l.x > W || l.y > H) continue;
      worst_solid = std::max(worst_solid, dist_to_lines(ov, false, l.x, l.y)); ++solid;
    }
    for (const OverlayGhost& g : ov.ghosts) {
      worst_ghost = std::max(worst_ghost, dist_to_lines(ov, true, g.x, g.y)); ++ghosts;
      // and it is where the reference ephemeris puts the body, hung on the N-body planet
      const orbitcam::Pose pose = s.body_pose();
      const Vec3 q = (bodies::state(jup, s.epoch).r - bodies::state(s.body, s.epoch).r) + (bodies::reference_state(g.body, s.epoch).r - bodies::reference_state(jup, s.epoch).r) - pose.rel;
      double px, py;
      if (cam::project(pose.basis, q, s.fov_deg * M_PI / 180, W, H, px, py)) worst_ghost_pos = std::max(worst_ghost_pos, std::hypot(px - g.x, py - g.y));
    }
    check(solid >= 3 && ghosts >= 3 && worst_solid < 1.0 && worst_ghost < 1.0 && worst_ghost_pos < 0.01, "solid and dashed lines through the positions");
    std::printf("  info whatif: %d moons on their solid line (worst %.3f px), %d hollow markers on the dashed line (worst %.3f px, position error %.4f px)\n", solid, worst_solid, ghosts, worst_ghost, worst_ghost_pos);
    // no ghosts without an experiment
    Session plain;
    plain.go_to(views::View::Moons, double(W) / H, true);
    check(build_overlay(plain, W, H, opt).ghosts.empty(), "no hollow markers without an experiment");
    // the sentence: after some time the biggest change is named
    const std::string sen = s.whatif_sentence();
    check(sen.find("from where it would really be around Jupiter") != std::string::npos, "sentence names the comparison");
    std::printf("  info whatif: \"%s\"\n", sen.c_str());
  }
  // the sentence in the system view, in the plain words of the brief
  {
    Session s;
    s.whatif_begin(sun, 0.5, aspect);
    run(s, 6.0);
    const std::string sen = s.whatif_sentence();
    check(sen.find(" km from where it would really be.") != std::string::npos || sen.find("million km") != std::string::npos || sen.find(" au ") != std::string::npos, "system sentence");
    std::printf("  info whatif: \"%s\"\n", sen.c_str());
  }
  // adaptive rate: a frame's integration over 12 ms drops one step and says so; not again at once
  {
    Session s;
    s.whatif_begin(sun, 0.5, aspect);
    check(s.rate == 2629800, "starts at 1 month/s");
    s.whatif_integration_ms(11.0);
    check(s.rate == 2629800 && s.whatif_notice.empty(), "under the limit: nothing");
    s.whatif_integration_ms(13.0);
    check(s.rate == 604800 && !s.whatif_notice.empty(), "over the limit: one step down and a notice");
    s.whatif_integration_ms(13.0);
    check(s.rate == 604800, "the next frames wait (cool-down)");
    for (int i = 0; i < 40; ++i) s.whatif_integration_ms(1.0);
    s.whatif_integration_ms(13.0);
    check(s.rate == 86400, "after the cool-down it can drop again");
    s.rate = 1;
    for (int i = 0; i < 40; ++i) s.whatif_integration_ms(1.0);
    s.whatif_integration_ms(50.0);
    check(s.rate == 1, "real time is the floor");
  }
  // the cost of the real thing
  {
    for (const int b : {sun, jup, io}) {
      Session s;
      s.whatif_begin(b, b == sun ? 0.5 : 100.0, aspect);
      s.whatif_integration_ms(0);
      s.paused = false;
      double total = 0, worst = 0;
      const int n = 120;
      for (int i = 0; i < n; ++i) {
        const auto t0 = std::chrono::steady_clock::now();
        s.tick(1.0 / 60);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        total += ms; worst = std::max(worst, ms);
      }
      std::printf("  info whatif: %s: %.2f ms per frame (worst %.2f) at %s, rate now %.0f s/s%s\n", b == sun ? "Sun x0.5" : b == jup ? "Jupiter x100" : "Io x100", total / n, worst, b == io ? "1 day/s" : "1 month/s", s.rate, s.whatif_notice.empty() ? "" : " (slowed)");
    }
  }
  // the end of the ephemeris: stop with a notice, never restart; a jump of the date restarts, with a notice
  {
    Session s;
    s.set_epoch(time::advance(bodies::ephemeris()->end(), -45.0 * 86400));
    s.whatif_begin(sun, 0.5, aspect);
    s.rate = 2629800;
    run(s, 5.0);
    bool finite = true;
    for (int i = 0; i < int(bodies::kCount); ++i) { const Vec3 p = bodies::position(i, s.epoch); finite = finite && std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }
    check(s.paused && s.whatif_notice.find("end of the ephemeris") != std::string::npos && time::diff(bodies::ephemeris()->end(), s.epoch) == 0.0, "stops at the end with a notice");
    check(s.whatif() && s.whatif_restarts == 0 && finite, "no restart, finite positions");
    Session j;
    j.whatif_begin(sun, 0.5, aspect);
    run(j, 1.0);
    j.set_epoch(time::advance(j.epoch, 500.0 * 86400));
    j.tick(1.0 / 60);
    check(j.whatif_restarts == 1 && j.whatif_notice.find("started again") != std::string::npos, "a jump restarts with a notice");
  }
  // the card: Start and Back to reality through the UI functions, and Travel is off during an experiment
  {
    Session s;
    UiState u;
    u.wi_body = jup; u.wi_factor = 100; u.whatif_open = true; u.ov.show = OrbitLines::Off;
    check(ui_start_whatif(u, s, aspect).empty() && !u.whatif_open && u.ov.show == OrbitLines::Auto && s.experiment, "Start closes the card, turns the lines on, starts");
    ui_key_h(u, s);
    check(!u.travel_open, "no Travel during an experiment");
    ui_back_to_reality(u, s, aspect);
    check(!s.experiment, "back to reality");
  }
  report(ok, "what if", "Start (Io x100: Moons view at 1 day/s; Jupiter x100, Sun x0.5: system at 1 month/s), Back to reality, solid/dashed lines and hollow markers within 1 px, sentence, adaptive rate at 12 ms, end of ephemeris, restarts with notice");
}

// ---- the final review: route playback, a date jump during an experiment, the order of the start date and the camera ---------------------------------
void test_route_player() {
  bool ok = true;
  auto check = [&](bool c, const char* what) { if (!c) { std::printf("  debug route: %s\n", what); ok = false; } };
  route::Route rt;
  rt.body = "earth"; rt.dist = 20; rt.initial_orbit_seconds = 1;
  for (const char* to : {"mars", "jupiter"}) { route::Hop h; h.to = to; h.beta = 0.99; h.playback_seconds = 20; h.orbit_seconds = 1; rt.hops.push_back(h); }
  const int fps = 10;
  Session probe;
  probe.set_distance_radii(rt.dist);
  // the premise of the old bug: from 20 radii start_hop returns true but the mode is still Orbit (the hop is only pending), so "while mode != Orbit" never waited
  check(probe.start_hop(bodies::find("mars")) && probe.mode == Mode::Orbit && probe.hop_pending(), "from 20 R the hop is pending with the mode still Orbit");
  Session s;
  s.body = bodies::find(rt.body);
  s.set_distance_radii(rt.dist);
  s.face_sun();
  Session classic = s;
  classic.aberration = classic.doppler = classic.light_time = false;
  int ticks = 0;
  const RoutePlay r = play_route(s, &classic, rt, fps, [&] { s.tick(1.0 / fps); classic.tick(1.0 / fps); ++ticks; });
  check(r.hops_done == 2 && r.hops_failed == 0 && !r.hit_limit, "both hops done");
  check(s.mode == Mode::Orbit && !s.hop_pending() && s.body == bodies::find("jupiter"), "ends in orbit around the last destination");
  check(classic.mode == Mode::Orbit && !classic.hop_pending() && classic.body == bodies::find("jupiter"), "the classic twin too");
  check(r.frames == ticks && r.frames > 2 * (20 * fps) + 4 * fps, "frames counted: every hop played in full plus the holds");
  report(ok, "route playback", "dist 20, Earth -> Mars -> Jupiter: both hops done, ends in orbit around Jupiter, %d frames (%.0f s at %d fps), classic twin in step", r.frames, r.frames / double(fps), fps);
}

// what-if beyond the Galilean moons, and long runs: the sentence names the right moon and planet for any moon set, the history stays bounded at 1 month/s for
// the whole ephemeris, nothing goes non-finite, and a body further away than the run remembers is said so (not drawn silently wrong)
void test_whatif_sets_and_long_run() {
  bool ok = true;
  auto check = [&](bool c, const std::string& what) { if (!c) { ok = false; std::printf("  debug what if sets: %s\n", what.c_str()); } };
  const int W = 1600, H = 900;
  const double a = double(W) / H;
  struct Set { const char* moon; const char* host; double factor = 100; };
  std::string shown;
  for (const Set& st : {Set{"titan", "Saturn"}, Set{"triton", "Neptune"}, Set{"charon", "Pluto", 10}, Set{"moon", "Earth"}, Set{"io", "Jupiter"}}) {
    Session s;
    s.body = bodies::find(st.moon);
    s.set_distance_radii(3.0);
    const int b = bodies::find(st.moon);
    check(s.whatif_begin(b, st.factor, a).empty(), std::string(st.moon) + " begins");  // Charon x10: x100 makes it 12 times heavier than Pluto and the pair collides (a merge, like Phobos into Mars below)
    check(display_name(bodies::catalogue()[size_t(s.body)].name) == st.host, std::string(st.moon) + ": its planet is selected");
    check(s.whatif_sentence().find("Nothing has moved") != std::string::npos, std::string(st.moon) + ": nothing moved at the start");
    for (int i = 0; i < 1200; ++i) s.tick(1.0 / 60);  // 20 s at 1 day/s = 20 days
    check(s.current_view(a) == View::Moons && s.rate == Session::kRateSteps[3], std::string(st.moon) + ": the Moons view at 1 day/s");
    // independent: the moon-minus-host offset of the run against the reference ephemeris, for every moon of the host
    int best = -1; double far = 0;
    const auto& cat = bodies::catalogue();
    for (int i = 0; i < int(cat.size()); ++i) {
      if (cat[size_t(i)].parent != s.body || !s.shown(i)) continue;  // not in the run: a small moon without moons.obe (v3 block 7)
      const double d = norm((bodies::position(i, s.epoch) - bodies::position(s.body, s.epoch)) - (bodies::reference_state(i, s.epoch).r - bodies::reference_state(s.body, s.epoch).r));
      if (d > far) { far = d; best = i; }
    }
    const std::string sentence = s.whatif_sentence();
    const std::string who = display_name(cat[size_t(best)].name);
    const std::string want = (who == "Moon" ? "The Moon" : who) + " is " + distance_text_m(far) + " from where it would really be around " + st.host + ".";
    check(best >= 0 && far > 1000.0, std::string(st.moon) + ": the moon moved");
    check(sentence == want, std::string(st.moon) + ": '" + sentence + "' != '" + want + "'");
    // The moon that moved most is the one whose mass changed where it is alone or dominant. Not for Io (Europa and Ganymede are locked to it in resonance)
    // nor, since v3, Titan: made 100 times heavier it pulls Iapetus (79-day orbit) further than its own orbit changes. The sentence names whichever moved
    // most, which the check above verifies independently.
    if (std::string(st.moon) != "io" && std::string(st.moon) != "titan") check(best == b, std::string(st.moon) + ": the moon whose mass changed is the one that moved most");
    if (shown.size() < 400) shown += (shown.empty() ? "" : " | ") + sentence;
    s.whatif_end(a);
  }
  // the long run: 1 month/s up to the end of the ephemeris from two years before it, with the camera at the distance limit
  {
    Session s;
    s.set_epoch(time::from_calendar(2037, 11, 1, 0, 0, 0));
    s.set_aspect(a);
    check(s.whatif_begin(bodies::find("mars"), 100.0, a).empty(), "long run begins");  // a mass that keeps the system together for 2 years (Jupiter x100 throws planets out past 400 au)
    std::string fell;  // v3: Phobos and Deimos, far too slow for the heavier Mars, fall into it: merged and said so, not flung out past the history
    s.set_distance_radii(s.max_distance() / s.current().radius);  // 150 au in a what-if: the farthest sight, 20 h of light to Neptune's far side
    s.tick(1.0 / 60);
    check(s.rate == Session::kRateSteps[5], "1 month/s");
    size_t biggest = 0;
    bool finite = true, ended = false, clamped = false;
    int frames = 0;
    for (; frames < 6000 && !ended; ++frames) {
      s.tick(1.0 / 60);
      if (s.rate != Session::kRateSteps[5]) s.rate = Session::kRateSteps[5];  // a slow machine drops it; the test is about the length of the run
      biggest = std::max(biggest, s.whatif_history_size());
      for (int i = 0; i < int(bodies::kCount); ++i) { const Vec3 p = bodies::position(i, s.epoch); finite = finite && std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }
      if (frames % 50 == 0) {  // the scene's lookups: light time from the far camera, then the next tick sees whether the history sufficed
        const Overlay ov = build_overlay(s, W, H, OverlayOptions{});
        finite = finite && !ov.labels.empty();
      }
      clamped = clamped || s.whatif_notice.find("remembers") != std::string::npos;
      if (fell.empty() && s.whatif_notice.find("fell into") != std::string::npos) fell = s.whatif_notice;
      ended = s.paused;
    }
    // one state per minute, plus the short last step of every frame inside the window (at 1 month/s a frame is 12 h, so at most 3 in 30 h)
    const size_t cap = size_t(Session::kWhatifHistoryS / 60.0) + 2 + 3;
    check(finite, "all positions finite");
    check(ended && s.whatif_notice.find("end of the ephemeris") != std::string::npos, "stops at the end of the ephemeris with its notice: '" + s.whatif_notice + "'");
    check(biggest <= cap, "history bounded: " + std::to_string(biggest) + " > " + std::to_string(cap));
    check(!clamped, "the 30 h history covers the farthest sight (no clamp notice during the run)");
    if (bodies::exists(bodies::find("phobos"), time::from_calendar(2037, 11, 1, 0, 0, 0))) {
      const auto mg = s.whatif_merges();
      check(mg.size() == 2 && mg[0].into == bodies::find("mars") && mg[1].into == bodies::find("mars"), "Phobos and Deimos merged into Mars");
      check(fell.find("Phobos and Deimos fell into Mars.") == 0 && !s.shown(bodies::find("phobos")), "the merge is told and the moons are no longer drawn: '" + fell + "'");
      std::printf("  info what if merge: %s\n", fell.c_str());
    }
    check(s.cam.distance > 0.99 * s.max_distance(), "the camera stayed at the distance limit");
    std::printf("  info what if long run: %d frames at 1 month/s to the end of the ephemeris, history at most %zu states (cap %zu), camera at 150 au\n", frames, biggest, cap);
  }
  // a body asked for further back than the run holds is reported, not drawn silently wrong
  {
    Session s;
    s.set_aspect(a);
    s.whatif_begin(bodies::find("jupiter"), 100.0, a);
    for (int i = 0; i < 600; ++i) s.tick(1.0 / 60);  // the history is full
    check(s.whatif_notice.find("remembers") == std::string::npos, "no notice before an overrun");
    kepler::State st;
    bodies::state(5, time::advance(s.epoch, -2 * Session::kWhatifHistoryS));  // asked for 60 h ago
    s.tick(1.0 / 60);
    check(s.whatif_notice.find("remembers") != std::string::npos, "a lookup beyond the history is reported");
    (void)st;
  }
  std::printf("  info what if sentences: %s\n", shown.c_str());
  report(ok, "what if sets and long run", "Titan, Triton, the Moon and Io x100, Charon x10: the sentence names the moon that moved and its planet; 1 month/s to 2040 with the camera at 150 au: bounded history, finite, ends with its notice; an overrun is reported");
}

// The probe tests need data/ephemeris/probes.obe; without it they would fail vacuously (and the path checks would dereference nothing): say so instead.
bool skip_without_probes(const char* name) {
  if (probes::active()) return false;
  std::printf("SKIP %-28s probe data not installed (run tools/fetch_data.sh, or set OHOP_DATA)\n", name);
  return true;
}

// v2 probes: which ones exist at a date, markers on the end of their paths, nothing without the file or in a what-if run
void test_probe_overlay() {
  if (skip_without_probes("probe markers and paths")) return;
  bool ok = true;
  auto check = [&](bool c, const std::string& what) { if (!c) std::printf("  debug probes: %s\n", what.c_str()); ok = ok && c; };
  const int W = 1280, H = 720;
  const double a = double(W) / H;
  const int sun = bodies::find("sun");
  auto far_session = [&](const time::Epoch& e) {
    Session s;
    s.set_aspect(a);
    s.set_epoch(e);
    s.select(sun);
    s.set_distance_radii(orbitcam::kMaxDistance / s.current().radius);
    s.set_direction(bodies::ecliptic_to_icrf({0, 0, 1}));
    s.cam.log_off = 0; s.cam.q_off = quat::Q{};
    s.fov_deg = 130;
    return s;
  };
  const struct { time::Epoch when; std::vector<int> want; } cases[] = {
      {time::from_calendar(1990, 1, 1, 0, 0, 0), {0, 1}},
      {time::from_calendar(2026, 12, 7, 0, 0, 0), {0, 1, 2, 3, 4}},
      {time::from_calendar(2035, 1, 1, 0, 0, 0), {0, 1, 2}}};
  double worst_gap = 0;
  for (const auto& c : cases) {
    const Session s = far_session(c.when);
    const Overlay ov = build_overlay(s, W, H, OverlayOptions{});
    std::vector<int> got;
    for (const OverlayProbe& p : ov.probes) got.push_back(p.probe);
    check(got == c.want, "year " + std::to_string(time::to_calendar(c.when).year) + ": " + std::to_string(got.size()) + " markers, wanted " + std::to_string(c.want.size()));
    for (const OverlayProbe& p : ov.probes) {
      double gap = 1e9;  // the marker against the nearest end of a piece of its own path
      for (const OverlayLine& l : ov.paths)
        if (l.probe == p.probe)
          for (const OverlayPoint& q : l.pts)
            if (q.ok) gap = std::min(gap, double(std::hypot(q.x - p.x, q.y - p.y)));
      worst_gap = std::max(worst_gap, gap);
      if (gap > 1.0) std::printf("  debug probes: %d in %d: gap %.1f, %zu pieces\n", p.probe, time::to_calendar(c.when).year, gap, ov.paths.size());
      check(p.text.find(" au") != std::string::npos, "label without a distance: " + p.text);
      check(ov.pick_probe(p.x, p.y, 12) >= 0, "a marker cannot be picked");
    }
  }
  check(worst_gap <= 1.0, "marker " + std::to_string(worst_gap) + " px from its path");
  Session off = far_session(cases[1].when);
  off.show_probes = false;
  check(build_overlay(off, W, H, OverlayOptions{}).probes.empty(), "the switch does not hide them");
  Session w = far_session(cases[1].when);
  check(w.whatif_begin(bodies::find("mars"), 100.0, a).empty(), "what if begins");
  check(build_overlay(w, W, H, OverlayOptions{}).probes.empty(), "probes drawn in a what-if run");
  Session far = far_session(cases[1].when);
  check(far.cam.distance > 700 * bodies::kAu, "the camera does not reach 800 au");
  check(far.whatif_begin(bodies::find("mars"), 100.0, a).empty(), "what if from far out");
  for (int i = 0; i < 200; ++i) far.tick(1.0 / 60);
  check(far.cam.distance <= 150.0 * bodies::kAu * 1.000001, "what if left the camera at " + std::to_string(far.cam.distance / bodies::kAu) + " au");
  check(far.whatif_notice.find("remembers") == std::string::npos, "history overrun from far out");
  const probes::Probes* keep = probes::active();
  probes::set_active(nullptr);
  check(build_overlay(far_session(cases[1].when), W, H, OverlayOptions{}).probes.empty(), "markers without the probe file");
  probes::set_active(keep);
  report(ok, "probe markers and paths", "1990: the Voyagers; 2026: all five; 2035: no Parker or JWST; marker within %.3f px of its path; none when hidden, in a what-if or without the file", worst_gap);
}

void test_probe_card() {
  if (skip_without_probes("probe card")) return;
  bool ok = true;
  auto check = [&](bool c, const std::string& what) { if (!c) std::printf("  debug probe card: %s\n", what.c_str()); ok = ok && c; };
  UiHeadless ui;
  for (const auto& size : {std::pair<float, float>{1280, 720}, std::pair<float, float>{2560, 1440}}) {
    UiState st;
    Session s;
    s.set_aspect(size.first / size.second);
    s.probe_card = 1;
    for (const int year : {2026, 1977}) {
      s.set_epoch(time::from_calendar(year, 1, 2, 0, 0, 0));  // Voyager 2 is not launched yet in January 1977
      for (int i = 0; i < 3; ++i) ui.frame(st, s, size.first, size.second, 1.0f, -1, -1);
      bool title = false;
      for (const UiRect& r : st.items) title = title || r.name == "probe_title";
      check(title, "no card");
      for (const UiControl& c : st.controls) check(c.tip, "control without a tooltip: " + c.name);
      const auto bad = ui_check_layout(st, size.first, size.second);
      check(bad.empty(), bad);
    }
    s.select(bodies::find("mars"));
    check(s.probe_card == -1, "choosing a body does not close the card");
  }
  report(ok, "probe card", "opens at 720p and 1440p, with and without data for the date, every control has a tooltip, closes when a body is chosen");
}

void test_probe_jumps() {
  if (skip_without_probes("flyby jumps and probe view")) return;
  bool ok = true;
  auto check = [&](bool c, const std::string& what) { if (!c) std::printf("  debug probe jumps: %s\n", what.c_str()); ok = ok && c; };
  const int W = 1280, H = 720;
  const double a = double(W) / H;
  for (const events::Event& e : events::all()) {
    Session s;
    s.set_aspect(a);
    s.jump_to(e);
    for (int i = 0; i < 90; ++i) s.tick(1.0 / 60);
    check(time::diff(s.epoch, e.when()) == 0.0 && s.paused, std::string(e.title) + ": date or pause");
    check(s.body == bodies::find(e.body), std::string(e.title) + ": focus");
    const Overlay ov = build_overlay(s, W, H, OverlayOptions{});
    bool marker = false, path = false;
    for (const OverlayProbe& p : ov.probes) marker = marker || (p.probe == e.probe && p.y > 0.13f * H && p.y < 0.87f * H && p.x > 0.05f * W && p.x < 0.95f * W);  // clear of the UI bars
    for (const OverlayLine& l : ov.paths) path = path || l.probe == e.probe;
    check(marker, std::string(e.title) + ": no marker clear of the bars");
    check(path, std::string(e.title) + ": no path on screen");
  }
  for (const auto& when : {time::from_calendar(2026, 12, 7, 0, 0, 0), time::from_calendar(2039, 12, 31, 0, 0, 0)}) {
    Session s;
    s.set_aspect(a);
    s.set_epoch(when);
    s.frame_probes(a);
    for (int i = 0; i < 90; ++i) s.tick(1.0 / 60);
    const Overlay ov = build_overlay(s, W, H, OverlayOptions{});
    check(s.body == 0, "the Sun is not in focus");
    check(ov.probes.size() == (time::to_calendar(when).year == 2026 ? 5u : 3u), "framing shows " + std::to_string(ov.probes.size()) + " probes");
  }
  report(ok, "flyby jumps and probe view", "8 events: date, planet, paused, marker and path on screen; the probe view holds every probe in 2026 and at the end of 2039");
}

// what the user is told when a probe or a flyby is not there, and the fade of the paths
void test_probe_availability() {
  bool ok = true;
  auto check = [&](bool c, const std::string& what) { if (!c) std::printf("  debug probe availability: %s\n", what.c_str()); ok = ok && c; };
  const time::Epoch y2035 = time::from_calendar(2035, 1, 1, 0, 0, 0), y1990 = time::from_calendar(1990, 1, 1, 0, 0, 0);
  const events::Event& neptune = events::all()[5];
  const probes::Probes* keep = probes::active();
  if (keep) {
    check(probe_unavailable(0, y2035).empty(), "Voyager 1 exists in 2035");
    check(probe_unavailable(3, y2035).find("ends 2030-01-01") != std::string::npos, "Parker in 2035: " + probe_unavailable(3, y2035));
    check(probe_unavailable(2, y1990).find("starts 2006-01-19") != std::string::npos, "New Horizons in 1990: " + probe_unavailable(2, y1990));
    check(event_unavailable(neptune).empty(), "the Neptune flyby is available");
  }
  probes::set_active(nullptr);  // a clone updated without fetching the new data
  check(!probe_unavailable(0, y1990).empty() && !event_unavailable(neptune).empty(), "no reason given without probe data");
  Session s;
  const time::Epoch before = s.epoch;
  const int body = s.body;
  check(!s.jump_to(neptune).empty(), "the jump claims to work without data");
  check(time::diff(s.epoch, before) == 0.0 && s.body == body, "a refused jump moved the date or the focus");
  probes::set_active(keep);
  if (!keep) {  // the checks above hold without the file; the ones below need it
    report(ok, "probe availability", "reasons for a missing file and a refused jump that changes nothing (probe data not installed: the date and path checks were skipped)");
    return;
  }
  check(s.jump_to(neptune).empty(), "the jump works with data");
  // the path fades with AGE: the four bands span equal times, whatever the sampling density
  const ProbePath& path = probe_path(*keep, 1);
  const double now = time::from_calendar(2026, 12, 7, 0, 0, 0).seconds();
  const size_t n = size_t(std::upper_bound(path.t.begin(), path.t.end(), now) - path.t.begin());
  const auto cuts = probe_band_cuts(path, n);
  for (int b = 1; b < 4; ++b) {
    const double want = path.t.front() + (now - path.t.front()) * b / 4;
    check(std::abs(path.t[cuts[size_t(b)]] - want) < 40 * 86400.0, "band " + std::to_string(b) + " starts " + std::to_string((path.t[cuts[size_t(b)]] - want) / 86400.0) + " days off");
  }
  report(ok, "probe availability", "reasons for probes outside their dates and for a missing file; a refused jump changes nothing; path bands span equal times");
}

void test_whatif_jumps() {
  bool ok = true;
  auto check = [&](bool c, const char* what) { if (!c) { std::printf("  debug whatif jump: %s\n", what); ok = false; } };
  const double aspect = 16.0 / 9;
  // a forward date edit of 300 days restarts at once, with a notice, in a bounded time and without a false "could not keep up"
  Session s;
  s.whatif_begin(0, 0.5, aspect);
  for (int i = 0; i < 60; ++i) s.tick(1.0 / 60);
  const double rate0 = s.rate;
  s.set_epoch(time::advance(s.epoch, 300.0 * 86400));
  const auto t0 = std::chrono::steady_clock::now();
  s.tick(1.0 / 60);
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  check(s.whatif_restarts == 1 && s.whatif_notice.find("started again") != std::string::npos, "a 300 day jump restarts with the notice");
  check(ms < 40.0, "the tick that carries the jump is bounded");
  check(s.rate == rate0, "no false 'could not keep up' after the jump");
  for (int i = 0; i < 30; ++i) s.tick(1.0 / 60);
  check(s.rate == rate0 && s.whatif_restarts == 1, "and none in the frames after it");
  // an ordinary run at 1 month/s, with an occasional long frame (0.1 s is the largest the window passes): no restart, no drop
  Session r;
  r.whatif_begin(0, 0.5, aspect);
  for (int i = 0; i < 400; ++i) r.tick(i % 50 == 49 ? 0.1 : 1.0 / 60);
  check(r.whatif_restarts == 0 && r.rate == 2629800.0 && r.whatif_notice.empty(), "1 month/s for 400 frames with long frames: no restart, no drop");
  // a backward jump still restarts
  Session b;
  b.whatif_begin(0, 0.5, aspect);
  for (int i = 0; i < 10; ++i) b.tick(1.0 / 60);
  b.set_epoch(time::advance(b.epoch, -5.0 * 86400));
  b.tick(1.0 / 60);
  check(b.whatif_restarts == 1, "a backward jump restarts");
  std::printf("  info whatif jump: 300 day edit handled in %.2f ms\n", ms);
  report(ok, "what if jumps", "300 day forward edit restarts with a notice in bounded time, no false rate drop, 1 month/s with long frames steady, backward jump restarts");
}

void test_start_date_order() {
  bool ok = true;
  // --over a surface point must give the same point whatever day the window starts on: the date has to be set before the camera is placed
  const int mars = bodies::find("mars"), oi = orient::find("mars");
  const time::Epoch days[2] = {time::from_calendar(2026, 11, 24, 3, 0, 0), time::from_calendar(2031, 7, 2, 19, 30, 0)};
  auto surface_point = [&](bool date_first, const time::Epoch& today, double& lat, double& lon) {
    Session s;
    s.body = mars;
    s.set_distance_radii(3.0);
    CameraArgs ca;
    ca.over = true; ca.over_lat = 20; ca.over_lon = 75;
    if (date_first) { apply_start_date(s, "", true, today); place_camera(s, ca); }
    else { place_camera(s, ca); apply_start_date(s, "", true, today); }  // the old order
    const Vec3 dir = normalize(s.camera_position() - s.body_position());
    const Vec3 b = normalize(orient::body_to_icrf(oi, s.epoch).apply_transpose(dir));
    lat = std::asin(b.z) * 180 / M_PI; lon = std::atan2(b.y, b.x) * 180 / M_PI;
  };
  double la[2], lo[2], oa[2], oo[2];
  for (int i = 0; i < 2; ++i) { surface_point(true, days[i], la[i], lo[i]); surface_point(false, days[i], oa[i], oo[i]); }
  const bool new_ok = std::abs(la[0] - 20) < 1e-6 && std::abs(lo[0] - 75) < 1e-6 && std::abs(la[1] - 20) < 1e-6 && std::abs(lo[1] - 75) < 1e-6;
  const bool old_wrong = std::abs(oo[1] - 75) > 1e-3 || std::abs(oa[1] - 20) > 1e-3;  // the old order lands elsewhere at another day
  // --date wins over today; a headless run keeps the fixed date
  Session d, h;
  apply_start_date(d, "2030-05-01 12:00:00", true, days[0]);
  const time::Epoch fixed = h.epoch;
  apply_start_date(h, "", false, days[1]);
  ok = new_ok && old_wrong && time::diff(d.epoch, time::from_calendar(2030, 5, 1, 12, 0, 0)) == 0.0 && time::diff(h.epoch, fixed) == 0.0;
  if (!ok) std::printf("  debug start date: new (%.6f, %.6f) (%.6f, %.6f) old-order (%.4f, %.4f) at the second day\n", la[0], lo[0], la[1], lo[1], oa[1], oo[1]);
  report(ok, "start date order", "--over 20,75 on Mars lands on 20.000,75.000 on two different days when the date is set first (the old order was off by %.2f deg of longitude); --date wins, headless keeps the fixed date", std::abs(oo[1] - 75));
}

void test_views_session() {
  test_view_fit();
  test_view_fit_bars();
  test_view_rules();
  test_view_transition();
  test_view_hop();
  test_view_epoch_end();
  test_view_markers();
  test_view_pick();
  test_select_framing();
  test_min_zoom();
  test_whatif_lines_zoom();
  test_line_stability();
  test_view_lines();
  test_view_overlay_speed();
  test_overlay_cache();
}
}  // namespace

// Every body of the catalogue has a surface map that loads, a rotation model to place it (the shader only textures a body with an IAU orientation),
// and, once rescaled to the Bond albedo as the shader does (albedo = bond * texel / mean texel luminance), its AREA-weighted mean albedo stays close
// to the Bond albedo: a map whose polar rows are much brighter or darker than its mean would otherwise skew the brightness of the body.
void test_body_textures() {
  int missing = 0, no_orient = 0, bad_albedo = 0, flat = 0;
  size_t n = 0;
  double worst = 1;
  std::string first_bad;
  for (const bodies::Body& b : bodies::catalogue()) {
    ++n;
    surface::Loaded t;
    if (!surface::texture_file(b.name)) { ++flat; continue; }  // v3: Deimos and Uranus' moons have no global map (a flat albedo; core test_textures says why)
    if (!try_load_surface(b.name, t)) { ++missing; if (first_bad.empty()) first_bad = std::string(b.name); continue; }
    if (orient::find(b.name) < 0) { ++no_orient; first_bad = std::string(b.name); }
    const bool usgs = b.name == "pluto" || b.name == "charon" || (b.parent >= 5 && b.name != "moon");  // the new USGS maps; the planets' maps have dark oceans and the like (Earth 0.59)
    if (b.emissive || !usgs) continue;
    double sum = 0, wsum = 0;
    for (int y = 0; y < t.map.h; ++y) {
      const double w = std::cos((0.5 - (y + 0.5) / t.map.h) * M_PI);
      double row = 0;
      for (int x = 0; x < t.map.w; ++x) {
        const size_t i = 3 * (size_t(y) * size_t(t.map.w) + size_t(x));
        row += 0.2126 * sky::half_to_float(t.map.rgb[i]) + 0.7152 * sky::half_to_float(t.map.rgb[i + 1]) + 0.0722 * sky::half_to_float(t.map.rgb[i + 2]);
      }
      sum += w * row / t.map.w; wsum += w;
    }
    const double ratio = (sum / wsum) / t.mean_luma;  // area-weighted mean albedo / Bond albedo
    if (ratio < 0.8 || ratio > 1.25) { ++bad_albedo; first_bad = std::string(b.name); }
    if (std::abs(std::log(ratio)) > std::abs(std::log(worst))) worst = ratio;
  }
  if (missing > 0)  // data not installed, not a defect (v3 block 7): say which and how to get them; the maps that are there are still checked below
    std::printf("SKIP body textures (%2d missing) first: %s (run code/tools/fetch_data.sh, or set OHOP_DATA)\n", missing, first_bad.c_str());
  report(no_orient == 0 && bad_albedo == 0 && flat == 6, "body textures", "%zu bodies (%d flat by design): %d without their map, %d without orientation, %d of the USGS maps with area-weighted albedo outside 0.8-1.25 of Bond (worst %.3f)%s%s", n, flat, missing, no_orient, bad_albedo, worst, first_bad.empty() ? "" : "; first: ", first_bad.c_str());
}

// Bodies that are not in focus use their own surface map, with their own orientation (the renderer's array of maps). A moon seen from its planet's
// frame, and a planet seen from its moon's, are rendered twice: with the context maps and without them (flat albedo). Both use the same Lambert shading, so
// the per-pixel ratio is the map's albedo over the flat albedo: 1 everywhere for a flat disc, the texture's own variation for a textured one. The
// ratio is compared with the map sampled on the CPU at the surface point of each pixel (box-filtered four times: about the mip the footprint asks for),
// and with the same prediction for a mirrored longitude, which must fit clearly worse.
// v3: Phobos as a triaxial ellipsoid (13.0 x 11.4 x 9.1 km, long axis towards Mars) through the real session -> shader path, against a double-precision
// CPU ray cast with the same rotation: the silhouette pixel by pixel (unlit), then the Lambert shading pixel by pixel (lit: the normal is the quadric's
// gradient, not the sphere's). The mean-radius sphere differs from the ellipsoid on many of the compared pixels, so a shader that ignored the shape fails.
void test_ellipsoid_gpu(gfx::Offscreen& off) {
  const int phobos = bodies::find("phobos");
  if (phobos < 0 || !bodies::exists(phobos, time::from_calendar(2026, 11, 23, 12, 0, 0))) { report(true, "ellipsoid silhouette", "no moons.obe: skipped"); return; }
  const int W = 960, H = 540;
  const Vec3 ax = bodies::triaxial_radii(phobos);
  const double Rm = bodies::catalogue()[size_t(phobos)].radius;
  for (const double lon : {0.0, 0.9, 2.1}) {
    Session s;
    s.body = phobos;
    s.set_epoch(time::from_calendar(2026, 11, 23, 12, 0, 0));
    s.orbit_turn_seconds = 0;
    s.set_distance_radii(3.0);
    s.cam.lon = lon; s.cam.lat = 0.35;
    s.fov_deg = 40;
    Scene sc = s.scene(W, H);
    gfx::SceneParams& p = sc.params;
    p.bodies[0] = p.bodies[size_t(phobos)];  // only Phobos (its surface map is the focus layer, looked up for index 18: not drawn at index 0)
    p.motion2[3] = 1.0f;
    p.cull[0] = 0;
    p.skyp[1] = 0;
    p.extra[0] = 0;  // no eclipses: Mars may be between Phobos and the Sun
    p.extra[3] = 0;  // no limb darkening of self-luminous discs
    const gfx::BodyParams& bp = p.bodies[0];
    const Vec3 C = bp.dir[3] * Vec3{bp.dir[0], bp.dir[1], bp.dir[2]};
    const Vec3 r0{bp.rot[0][0], bp.rot[0][1], bp.rot[0][2]}, r1{bp.rot[1][0], bp.rot[1][1], bp.rot[1][2]}, r2{bp.rot[2][0], bp.rot[2][1], bp.rot[2][2]};
    const Vec3 sun{bp.sun[0], bp.sun[1], bp.sun[2]};
    cam::Basis b;
    b.fwd = {p.fwd[0], p.fwd[1], p.fwd[2]}; b.right = {p.right[0], p.right[1], p.right[2]}; b.up = {p.up[0], p.up[1], p.up[2]};
    const double fov = 2 * std::atan(double(p.view[0]));
    // the scaled closest approach f (< 1: a hit) and, for a hit, the normal there
    auto cast = [&](const Vec3& d, double& f, Vec3& n) {
      const Vec3 o = -1.0 * C;  // camera relative to the centre
      const Vec3 q0{dot(r0, o) / ax.x, dot(r1, o) / ax.y, dot(r2, o) / ax.z}, qd{dot(r0, d) / ax.x, dot(r1, d) / ax.y, dot(r2, d) / ax.z};
      const double A = dot(qd, qd), Bq = dot(q0, qd);
      f = dot(q0, q0) - Bq * Bq / A;
      if (f >= 1) return;
      const double sh = (-Bq - std::sqrt(Bq * Bq - A * (dot(q0, q0) - 1))) / A;
      const Vec3 pb = q0 + sh * qd;  // on the unit sphere of the scaled frame
      const Vec3 g{pb.x / ax.x, pb.y / ax.y, pb.z / ax.z};  // gradient in the body frame (the scaled point over the semi-axes)
      n = normalize(g.x * r0 + g.y * r1 + g.z * r2);
    };
    // 1. silhouette, unlit
    gfx::SceneParams pu = p;
    pu.bodies[0].phys[2] = 1.0f;
    const gfx::Shot su = off.render(pu, 1.0f, W, H);
    // 2. lit, flat albedo
    const gfx::Shot sl = off.render(p, 1.0f, W, H);
    const double E = double(p.gain[0]) * bp.phys[1] * bp.sun[3];
    int hits = 0, bad_mask = 0, bad_lit = 0, skipped = 0, differ_sphere = 0;
    double worst_lit = 0;
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) {
        const Vec3 d = cam::pixel_ray(b, x + 0.5, y + 0.5, W, H, fov);
        double f; Vec3 n;
        cast(d, f, n);
        if (std::abs(f - 1) < 4e-3) { ++skipped; continue; }  // the limb: float and double may disagree
        const bool hit = f < 1;
        const double miss_sphere = norm(cross(C, d)) / Rm;
        if (hit != (miss_sphere < 1)) ++differ_sphere;
        const size_t k = 4 * (size_t(y) * W + size_t(x));
        if (hit != (su.hdr[k] > 0.5f)) ++bad_mask;
        if (!hit) continue;
        ++hits;
        const double want = E * std::max(dot(n, sun), 0.0), got = sl.hdr[k];
        worst_lit = std::max(worst_lit, std::abs(got - want) / E);
        if (std::abs(got - want) > 2e-3 * E) ++bad_lit;
      }
    report(bad_mask == 0 && bad_lit == 0 && hits > 5000 && differ_sphere > hits / 20, "ellipsoid silhouette",
           "Phobos lon %.1f: %d pixels on it, %d where the mean sphere differs, mask %d bad, shading %d bad (worst %.1e of full), %d limb skipped",
           lon, hits, differ_sphere, bad_mask, bad_lit, worst_lit, skipped);
  }
}

// v3 block 6: the spacecraft models. The shader's ray casting and shading against craft.hpp in double precision, from the very parameters the
// session hands the shader: each pixel's part (a flat value per part), then the lit image (sunlight, shadows between parts, the planet's light).
// Pixels where five rays across the pixel disagree on the part, or on the light (an edge of a shadow or a highlight), are left out.
void test_craft_gpu(gfx::Offscreen& off) {
  struct Case { const char* key; int y, mo, d, h; double dlon, dlat; };
  const Case cases[] = {{"iss", 2026, 12, 19, 12, 0, 0}, {"iss", 2026, 12, 19, 12, 1.2, -0.5}, {"hubble", 2026, 12, 19, 12, 2.0, 0.3},
                        {"voyager1", 2026, 12, 19, 12, 0, 0}, {"newhorizons", 2015, 7, 14, 11, 0.9, 0}, {"parker", 2024, 12, 24, 12, 1.4, 0},
                        {"jwst", 2026, 12, 19, 12, 0, 0}, {"jwst", 2026, 12, 19, 12, 2.4, 0.4}};
  const int W = 960, H = 540;
  auto part_of = [](const gfx::PartParams& q) {
    craft::Part p;
    p.kind = craft::Kind(int(q.c[3] + 0.5f));
    p.sides = int(q.mat[3] + 0.5f);
    p.centre = {q.c[0], q.c[1], q.c[2]};
    p.ex = {q.ex[0], q.ex[1], q.ex[2]}; p.ey = {q.ey[0], q.ey[1], q.ey[2]}; p.ez = {q.ez[0], q.ez[1], q.ez[2]};
    p.half = {q.ex[3], q.ey[3], q.ez[3]};
    return p;
  };
  for (const Case& c : cases) {
    Session s;
    s.set_epoch(time::from_calendar(c.y, c.mo, c.d, c.h, 0, 0));
    s.orbit_turn_seconds = 0;
    s.fov_deg = 40;
    s.set_aspect(double(W) / H);
    const int sat = satellites::find(c.key);
    int pr = -1;
    for (int j = 0; j < int(probes::catalogue().size()); ++j)
      if (probes::catalogue()[size_t(j)].key == c.key) pr = j;
    if (sat >= 0) s.select_sat(sat);
    else s.select_probe(pr);
    s.close_up(true);
    if (s.focus_sat < 0 && s.focus_probe < 0) { report(true, "craft models", "%s: no position on this date (no probes.obe?): skipped", c.key); continue; }
    s.cam.lon += c.dlon;
    s.cam.lat = std::clamp(s.cam.lat + c.dlat, -1.4, 1.4);
    Scene sc = s.scene(W, H);
    gfx::SceneParams& p = sc.params;
    const gfx::CraftParams cp0 = p.craft.craft[0];
    const bool drawn = cp0.pos[3] > 0;
    // the overlay agrees: no marker over a drawn model
    const Overlay ov = build_overlay(s, W, H, OverlayOptions{});
    bool resolved = false;
    for (const OverlayProbe& m : sat >= 0 ? ov.sats : ov.probes) resolved = resolved || (m.probe == (sat >= 0 ? sat : pr) && m.resolved);
    // the attitude, read back from the parameters: arrays square on to the Sun (ISS), the dish to the Earth (Voyager, New Horizons), the shield to the Sun
    const Vec3 sun{cp0.sun[0], cp0.sun[1], cp0.sun[2]};
    const int first = int(cp0.misc[1] + 0.5f), np = int(cp0.misc[2] + 0.5f);
    double att_err = 0;
    const Vec3 craft_pos = s.camera_position() + Vec3{cp0.pos[0], cp0.pos[1], cp0.pos[2]};
    const Vec3 to_earth = normalize(bodies::position(bodies::find("earth"), s.epoch) - craft_pos);
    const craft::Model* model = craft::model(c.key);
    for (int k = 0; k < np && model; ++k) {
      const gfx::PartParams& q = p.craft.parts[first + k];
      const Vec3 ez{q.ez[0], q.ez[1], q.ez[2]};
      if (model->parts[size_t(k)].track == craft::Track::SunTwoAxis) att_err = std::max(att_err, 1 - dot(ez, sun));
      if ((std::string(c.key) == "voyager1" || std::string(c.key) == "newhorizons") && model->parts[size_t(k)].kind == craft::Kind::Dish && k == 1) att_err = std::max(att_err, 1 - dot(ez, to_earth));
      if ((std::string(c.key) == "parker" || std::string(c.key) == "jwst") && k == 0) att_err = std::max(att_err, 1 - dot(ez, sun));
    }
    // only the craft: no bodies, no sky, no second craft
    p.motion2[3] = 0; p.cull[0] = 0; p.skyp[1] = 0;
    for (auto& r : p.rings) r.pole[3] = -1.0f;
    p.craft.craft[1].pos[3] = 0;
    gfx::SceneParams pid = p;
    pid.craft.craft[0].flags[0] = 1;
    const gfx::Shot sid = off.render(pid, 1.0f, W, H), slit = off.render(p, 1.0f, W, H);
    std::vector<craft::Part> parts;
    std::vector<craft::Material> mats;
    for (int k = 0; k < np; ++k) {
      const gfx::PartParams& q = p.craft.parts[first + k];
      parts.push_back(part_of(q));
      mats.push_back({{q.mat[0], q.mat[1], q.mat[2]}, {q.spec[0], q.spec[1], q.spec[2]}, q.spec[3]});
    }
    craft::Light L;
    L.sun = sun; L.sun_irr = cp0.sun[3];
    L.shine = {cp0.shine[0], cp0.shine[1], cp0.shine[2]}; L.shine_rad = cp0.shine[3]; L.shine_sin_rho = cp0.misc[0];
    const double gain = p.gain[0], ref = gain * std::max(double(cp0.sun[3]), 1e-30);
    cam::Basis b;
    b.fwd = {p.fwd[0], p.fwd[1], p.fwd[2]}; b.right = {p.right[0], p.right[1], p.right[2]}; b.up = {p.up[0], p.up[1], p.up[2]};
    const double fov = 2 * std::atan(double(p.view[0]));
    // a 2 % shift of the whole model along the camera's right: how many compared pixels would change part (the test's sensitivity)
    std::vector<craft::Part> moved = parts;
    for (craft::Part& q : moved) q.centre = q.centre + (0.02 * model->view_radius()) * b.right;
    int on = 0, bad_id = 0, edge = 0, compared = 0, bad_lit = 0, shade_edge = 0, would_move = 0;
    double worst = 0;
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) {
        const double off_px[5][2] = {{0.5, 0.5}, {0.2, 0.2}, {0.8, 0.2}, {0.2, 0.8}, {0.8, 0.8}};
        craft::Hit hs[5];
        Vec3 ds[5];
        bool same = true;
        for (int k = 0; k < 5; ++k) {
          ds[k] = cam::pixel_ray(b, x + off_px[k][0], y + off_px[k][1], W, H, fov);
          hs[k] = craft::cast(parts, {0, 0, 0}, ds[k]);
          same = same && hs[k].part == hs[0].part;
        }
        if (!same) { ++edge; continue; }
        const size_t i4 = 4 * (size_t(y) * W + size_t(x));
        const int got_id = int(std::lround(sid.hdr[i4]));
        if (got_id != hs[0].part + 1) ++bad_id;
        if (hs[0].part < 0) continue;
        ++on;
        if (craft::cast(moved, {0, 0, 0}, ds[0]).part != hs[0].part) ++would_move;
        Vec3 rads[5];
        for (int k = 0; k < 5; ++k) rads[k] = gain * craft::radiance(parts, hs[k].part, hs[k].t * ds[k], hs[k].n, ds[k], L, true, &mats[size_t(hs[k].part)]);
        bool smooth = true;
        for (int k = 1; k < 5; ++k) smooth = smooth && norm(rads[k] - rads[0]) <= 0.02 * std::max(norm(rads[0]), ref);
        if (!smooth) { ++shade_edge; continue; }
        ++compared;
        const double scale = std::max({ref, rads[0].x, rads[0].y, rads[0].z});
        const double e = std::max({std::abs(slit.hdr[i4] - rads[0].x), std::abs(slit.hdr[i4 + 1] - rads[0].y), std::abs(slit.hdr[i4 + 2] - rads[0].z)}) / scale;
        worst = std::max(worst, e);
        if (e > 3e-3) ++bad_lit;
      }
    report(drawn && resolved && att_err < 1e-5 && on > 2000 && bad_id == 0 && bad_lit == 0 && compared > on / 2 && would_move > 100, "craft models",
           "%s lon %+.1f: %d px on it (%d parts), %d edge px skipped; part ids %d bad; lit %d compared, %d bad (worst %.1e), %d shading-edge px; "
           "a 2%% shift changes %d px; attitude error %.1e; marker hidden %d",
           c.key, c.dlon, on, np, edge, bad_id, compared, bad_lit, worst, shade_edge, would_move, att_err, int(resolved));
  }
  // in the Earth's shadow the ISS is dark: find the first umbra on its orbit after the date
  {
    Session s;
    s.set_epoch(time::from_calendar(2026, 12, 19, 12, 0, 0));
    s.orbit_turn_seconds = 0;
    s.fov_deg = 40;
    s.select_sat(satellites::find("iss"));
    s.close_up(true);
    const time::Epoch t0 = s.epoch;
    double lit_mean = -1, dark_mean = -1, dark_sun = -1;
    for (int k = 0; k < 400 && (lit_mean < 0 || dark_mean < 0); ++k) {
      s.set_epoch(time::advance(t0, 30.0 * k));
      Scene sc = s.scene(W, H);
      gfx::SceneParams& p = sc.params;
      const float vis = p.craft.craft[0].sun[3];
      const bool want_lit = lit_mean < 0 && vis > 0.5f, want_dark = dark_mean < 0 && vis == 0.0f;
      if (!want_lit && !want_dark) continue;
      p.motion2[3] = 0; p.cull[0] = 0; p.skyp[1] = 0;
      for (auto& r : p.rings) r.pole[3] = -1.0f;
      gfx::SceneParams pid = p;
      pid.craft.craft[0].flags[0] = 1;
      const gfx::Shot sid = off.render(pid, 1.0f, W, H), slit = off.render(p, 1.0f, W, H);
      double sum = 0;
      int n = 0;
      for (size_t i = 0; i < size_t(W) * H; ++i)
        if (sid.hdr[4 * i] > 0.5f) { sum += slit.hdr[4 * i] + slit.hdr[4 * i + 1] + slit.hdr[4 * i + 2]; ++n; }
      const double mean = n ? sum / (3 * n) : -1;
      if (want_lit) lit_mean = mean;
      else { dark_mean = mean; dark_sun = vis; }
    }
    {  // what the models cost: the sunlit ISS close-up at 3840 x 2160, with and without the model (median of 15 frames each)
      Session q;
      q.set_epoch(time::from_calendar(2026, 12, 19, 11, 35, 0));
      q.fov_deg = 40;
      q.select_sat(satellites::find("iss"));
      q.close_up(true);
      Scene sc = q.scene(3840, 2160);
      gfx::SceneParams without = sc.params;
      without.craft.craft[0].pos[3] = 0;
      std::vector<double> a, b;
      for (int k = 0; k < 15; ++k) {
        a.push_back(off.render(sc.params, 1.0f, 3840, 2160).timings.scene_ms);
        b.push_back(off.render(without, 1.0f, 3840, 2160).timings.scene_ms);
      }
      std::sort(a.begin(), a.end());
      std::sort(b.begin(), b.end());
      std::printf("info  craft cost: ISS close-up over the Earth at 3840x2160, scene pass %.3f ms with the model, %.3f ms without (median of 15)\n", a[7], b[7]);
    }
    report(lit_mean > 0 && dark_mean >= 0 && dark_mean < 0.05 * lit_mean && dark_sun == 0, "craft in eclipse",
           "ISS: mean radiance %.3g in sunlight, %.3g in the Earth's umbra (%.1f%%; the Earth's night side lights it a little)", lit_mean, dark_mean,
           lit_mean > 0 ? 100 * dark_mean / lit_mean : -1.0);
  }
}

void test_context_textures_gpu(gfx::Offscreen& off) {
  struct Case { const char* focus; const char* target; double dist_radii; };
  const Case cases[] = {{"earth", "moon", 60}, {"jupiter", "io", 14}, {"jupiter", "ganymede", 20}, {"io", "jupiter", 8}, {"jupiter", "europa", 20}, {"pluto", "charon", 20}};
  const int W = 640, H = 360, R_PX = 100;
  bool ok = true;
  double worst_cv = 1e9, worst_fit = 0, worst_mirror = 1e9;
  int n_cases = 0;
  std::string detail;
  for (const Case& c : cases) {
    const int target = bodies::find(c.target), host = bodies::find(c.focus);
    const char* tf = surface::texture_file(c.target);
    surface::Loaded map;
    if (!tf || !surface::load(data_path(std::string("textures/") + tf), 2048, map, nullptr)) { std::printf("SKIP context textures %s: map not installed\n", c.target); continue; }
    Session s;
    s.body = host;
    s.set_epoch(time::from_calendar(2026, 11, 23, 12, 0, 0));
    s.set_distance_radii(c.dist_radii);
    s.fov_deg = 40;
    s.orbit_turn_seconds = 0;
    {  // the date within two days (a moon goes round its planet in that time) on which the target is seen nearest to full
      const time::Epoch e0 = s.epoch;
      double best = -2;
      time::Epoch best_e = e0;
      for (int k = 0; k < 96; ++k) {
        s.set_epoch(time::advance(e0, 1800.0 * k));
        s.face_sun(0.4);
        const Vec3 tp = bodies::position(target, s.epoch);
        const double full = dot(normalize(bodies::position(0, s.epoch) - tp), normalize(s.camera_position() - tp));
        if (full > best) { best = full; best_e = s.epoch; }
      }
      s.set_epoch(best_e);
      s.face_sun(0.4);
    }
    const std::vector<int> wanted0 = s.wanted_context_textures(H, 0.05);
    const bool ctx_wanted = std::find(wanted0.begin(), wanted0.end(), target) != wanted0.end();
    Session flat = s;  // no context maps
    // the target must be the "wanted" kind of body here; load every wanted map, as the window would over a few frames
    for (int guard = 0; guard < 20 && !s.wanted_context_textures(H, 0.05).empty(); ++guard) apply_context_textures(off, s, H, 1, 0.05);
    const bool uploaded = s.ctx_tex[size_t(target)].texel_angle > 0;
    if (!uploaded) std::printf("  debug %s: failed %d, still wanted %zu\n", c.target, int(s.ctx_tex[size_t(target)].failed), s.wanted_context_textures(H, 0.05).size());
    auto aim = [&](Session& q) {
      Scene sc = q.scene(W, H);
      gfx::BodyParams& bp = sc.params.bodies[target];
      const Vec3 f{bp.dir[0], bp.dir[1], bp.dir[2]};
      const Vec3 r = normalize(cross(f, Vec3{0, 0, 1})), u = cross(r, f);
      auto put3 = [](float* d, Vec3 v) { d[0] = float(v.x); d[1] = float(v.y); d[2] = float(v.z); d[3] = 0; };
      put3(sc.params.fwd, f); put3(sc.params.right, r); put3(sc.params.up, u);
      const double a = std::asin(bodies::catalogue()[size_t(target)].radius / bp.dir[3]);
      sc.params.view[0] = float(std::tan(a) * (H / 2.0) / R_PX);  // the disc is R_PX pixels in radius
      sc.params.cull[0] = 0;  // the camera was re-aimed by hand: the session's culled list was for its own view, so draw every body
      sc.params.motion2[3] = float(bodies::catalogue().size());
      return sc;
    };
    const Scene st = aim(s), sf = aim(flat);
    const gfx::Shot a = off.render(st.params, st.exposure, W, H), b = off.render(sf.params, sf.exposure, W, H);
    const gfx::BodyParams& bp = st.params.bodies[target];
    const Vec3 C = bp.dir[3] * Vec3{bp.dir[0], bp.dir[1], bp.dir[2]};
    const double R = bodies::catalogue()[size_t(target)].radius;
    const double tanv = st.params.view[0];
    // CPU: the map, box-filtered by 4, sampled bilinearly (u wraps)
    const int mw = map.map.w / 4, mh = map.map.h / 4;
    std::vector<double> ds(size_t(mw) * mh * 3);
    for (int y = 0; y < mh; ++y)
      for (int x = 0; x < mw; ++x)
        for (int ch = 0; ch < 3; ++ch) {
          double sum = 0;
          for (int j = 0; j < 4; ++j) for (int i = 0; i < 4; ++i) sum += sky::half_to_float(map.map.rgb[3 * (size_t(4 * y + j) * size_t(map.map.w) + size_t(4 * x + i)) + size_t(ch)]);
          ds[3 * (size_t(y) * mw + x) + size_t(ch)] = sum / 16;
        }
    auto sample = [&](double u, double v, int ch) {
      const double fx = u * mw - 0.5, fy = std::clamp(v * mh - 0.5, 0.0, mh - 1.0);
      const int x0 = int(std::floor(fx)), y0 = int(std::floor(fy)), y1 = std::min(y0 + 1, mh - 1);
      const double tx = fx - x0, ty = fy - y0;
      auto at = [&](int x, int y) { return ds[3 * (size_t(y) * mw + size_t(((x % mw) + mw) % mw)) + size_t(ch)]; };
      return (1 - ty) * ((1 - tx) * at(x0, y0) + tx * at(x0 + 1, y0)) + ty * ((1 - tx) * at(x0, y1) + tx * at(x0 + 1, y1));
    };
    std::vector<double> ratios;
    double err = 0, err_mirror = 0;
    int npts = 0;
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) {
        const double dx = x + 0.5 - W / 2.0, dy = y + 0.5 - H / 2.0;
        if (dx * dx + dy * dy > 0.8 * 0.8 * R_PX * R_PX) continue;
        const size_t k = 4 * (size_t(y) * W + x) + 1;  // green channel
        const double lf = b.hdr[k], lt = a.hdr[k];
        if (lf <= 1e-6) continue;  // night side and the sky
        ratios.push_back(lt / lf);
        if ((x % 7) || (y % 7)) continue;
        // CPU prediction at this pixel: the ray hits the sphere, the normal in the body-fixed frame
        const Vec3 d = normalize(Vec3{st.params.fwd[0], st.params.fwd[1], st.params.fwd[2]} + (dx / (W / 2.0) * tanv * (double(W) / H)) * Vec3{st.params.right[0], st.params.right[1], st.params.right[2]} -
                                 (dy / (H / 2.0) * tanv) * Vec3{st.params.up[0], st.params.up[1], st.params.up[2]});
        const double dc = dot(d, C), disc = dc * dc - dot(C, C) + R * R;
        if (disc <= 0) continue;
        const double t = dc - std::sqrt(disc);
        const Vec3 nrm = (1.0 / R) * (t * d - C);
        const Vec3 nb{bp.rot[0][0] * nrm.x + bp.rot[0][1] * nrm.y + bp.rot[0][2] * nrm.z, bp.rot[1][0] * nrm.x + bp.rot[1][1] * nrm.y + bp.rot[1][2] * nrm.z,
                      bp.rot[2][0] * nrm.x + bp.rot[2][1] * nrm.y + bp.rot[2][2] * nrm.z};
        const double v = 0.5 - std::asin(std::clamp(nb.z, -1.0, 1.0)) / M_PI;
        const double u = 0.5 + std::atan2(nb.y, nb.x) / (2 * M_PI);
        const double want = sample(u, v, 1) / map.mean_luma, want_m = sample(1.0 - u, v, 1) / map.mean_luma;
        err += std::abs(lt / lf - want) / std::max(want, 0.05); err_mirror += std::abs(lt / lf - want_m) / std::max(want_m, 0.05);
        ++npts;
      }
    double mean = 0, var = 0;
    for (double r : ratios) mean += r;
    mean /= std::max<size_t>(1, ratios.size());
    for (double r : ratios) var += (r - mean) * (r - mean);
    const double cv = ratios.empty() ? 0 : std::sqrt(var / double(ratios.size())) / mean;
    const bool good = ctx_wanted && uploaded && ratios.size() > 2000 && npts > 100 && cv > 0.08 && err / npts < 0.12 && err_mirror / npts > 1.8 * err / npts;
    if (!good) std::printf("  debug %s from %s: wanted %d uploaded %d, %zu px, cv %.3f, fit err %.3f, mirrored err %.3f\n", c.target, c.focus, ctx_wanted, uploaded, ratios.size(), cv, npts ? err / npts : -1, npts ? err_mirror / npts : -1);
    ok = ok && good;
    ++n_cases;
    worst_cv = std::min(worst_cv, cv);
    worst_fit = std::max(worst_fit, npts ? err / npts : 1.0);
    worst_mirror = std::min(worst_mirror, npts ? err_mirror / std::max(1e-9, err) : 0.0);
    char buf[96];
    std::snprintf(buf, sizeof buf, "%s%s cv %.2f err %.3f", detail.empty() ? "" : "; ", c.target, cv, npts ? err / npts : 0.0);
    detail += buf;
  }
  report(ok && n_cases >= 4, "textures of bodies not in focus", "%d bodies (Moon, Io, Ganymede, Jupiter from Io, Europa, Charon): texture variation (cv of albedo ratio) >= %.2f, CPU map prediction off by %.3f on average at worst, a mirrored longitude %.1fx worse; %s", n_cases, worst_cv, worst_fit, worst_mirror, detail.c_str());
}

int run_selftest(const std::string& shader_dir) {
  // v3 block 7: nearly every check compares with real positions, so without the ephemeris the run would fail (or pass) for the wrong reason.
  // Say so in one line and report "skipped" (ctest: SKIP_RETURN_CODE 77).
  if (!bodies::ephemeris()) {
    std::printf("SKIP selftest: it needs data/ephemeris/orbit-hop.obe (run code/tools/fetch_data.sh, or set OHOP_DATA); ctest -LE needs_data runs the "
                "checks that need no data\n");
    return kSelftestSkipped;
  }
  gfx::reset_validation_counters();
  gfx::Context ctx({.validate = true});
  std::printf("GPU: %s (Vulkan %u.%u.%u), validation %s\n", ctx.props.deviceName, VK_API_VERSION_MAJOR(ctx.props.apiVersion), VK_API_VERSION_MINOR(ctx.props.apiVersion),
              VK_API_VERSION_PATCH(ctx.props.apiVersion), ctx.validating ? "ON" : "off");
  {
    gfx::Offscreen off(ctx, shader_dir);
    test_silhouette(off);
    test_session_silhouette(off);
    test_parity(off);
    test_tonemap(off);
    test_sky(off);
    test_doppler_colour(off);
    test_penrose(off);
    test_beta_zero(off);
    test_point_flux(off);
    test_compression_invariance();
    test_session_no_roll();
    test_session_drag_signs();
    test_zoom_leaves_rates();
    test_orbit_pauses_for_drag();
    test_free_look_no_drift();
    test_camera_outside_bodies();
    test_select_continuity();
    test_hop_start_far();
    test_input_hygiene();
    test_hop_no_roll();
    test_orbit_lines();
    test_hop_arrival();
    test_hop_waypoint();
    test_rings_gpu(off);
    test_eclipse_gpu(off);
    test_atmosphere_gpu(off);
    test_limb_height_gpu(off);
    test_ride_along_gpu(off);
    test_titan_colour_gpu(off);
    test_hdr10_gpu(off);
    test_hdr_window_gpu(off);
    test_bloom_gpu(off);
    test_limb_darkening_gpu(off);
    test_exposure_gpu(off);
    test_exposure_session();
    test_city_lights_visible(off);
    test_body_culling(off);
    test_probe_overlay();
  test_probe_card();
  test_probe_jumps();
  test_probe_availability();
  test_views_session();
    test_ui_logic();
    test_ui_layout();
    test_ui_fixes();
    test_info_panel();
    test_whatif();
    test_route_player();
    test_whatif_jumps();
    test_whatif_sets_and_long_run();
    test_start_date_order();
    test_body_textures();
    test_context_textures_gpu(off);
    test_ellipsoid_gpu(off);
    test_craft_gpu(off);
    ViewSettings v;
    const gfx::Shot s = off.render(make_params(v, 1920, 1080), 1.0f, 1920, 1080);
    std::printf("info  1080p scene %.3f ms, tone-map %.3f ms\n", s.timings.scene_ms, s.timings.tonemap_ms);
  }
  report(gfx::validation_errors() == 0 && gfx::validation_warnings() == 0, "validation layers", "%d errors, %d warnings", gfx::validation_errors(), gfx::validation_warnings());
  std::printf("%s (%d failure%s)\n", g_fail ? "SELFTEST FAILED" : "SELFTEST OK", g_fail, g_fail == 1 ? "" : "s");
  return g_fail;
}
