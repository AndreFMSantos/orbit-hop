#pragma once
// The no-roll orbit camera. The camera sits at (distance, longitude, latitude) about its focus, in a frame whose z axis is a polar axis (a body's
// IAU north pole, or the ecliptic pole for the system view), and looks at the focus; free look adds a yaw/pitch offset. Image up is the direction
// of increasing latitude and image right is east, which depends on the longitude only, so right is perpendicular to the polar axis for every
// camera position, the poles included: no gesture can roll the image. Everything is relative to the focus, in double: no large coordinates ever
// reach the camera maths, so the view is stable at Neptune as well as at the Moon.
//
// Zooming out blends the focus from the body to the Sun and the frame from the body's pole to the ecliptic (system_weight), so the same camera
// goes continuously from a planet to the whole solar system.
//
// Teleport: the camera jumps to the new body at once, but the displayed orientation and distance start from the old view and decay to the
// target on a ~0.5 s real-time scale. Orientation uses a world-space offset rotation q_off applied on top of the target, so the body stays
// exactly centred however fast simulation time runs.
#include <algorithm>
#include <cmath>

#include "bodies.hpp"
#include "camera.hpp"
#include "orientation.hpp"
#include "quat.hpp"
#include "timebase.hpp"
#include "vec3.hpp"

namespace ohop::orbitcam {

using quat::Q;
using quat::rotate;
using quat::from_axis_angle;
using quat::slerp;
using quat::angle_between;
using quat::from_bases;

constexpr double kPi = 3.14159265358979323846;
constexpr double kHalfPi = 0.5 * kPi;
constexpr double kMaxDistance = 800.0 * 1.495978707e11;  // m (800 au: Voyager 1 is 219 au out at the end of 2039, which a 40 deg view fits from 692 au)
constexpr double kMinRadii = 1.2;                         // closest approach, in radii of the focus body (altitude 0.2 R: surface detail still readable, no limb/ring artefacts)

// position on a circular orbit of radius r: inclination to the equator plane (z = ICRF north), longitude of the ascending node, and
// phase = angle from the ascending node along the orbit. Legacy: only the CLI --inc/--node/--phase conversion and its tests use it.
inline Vec3 orbit_offset(double r, double inc, double node, double phase) {
  const double cO = std::cos(node), sO = std::sin(node), ci = std::cos(inc), si = std::sin(inc), c = std::cos(phase), s = std::sin(phase);
  const Vec3 P{cO, sO, 0}, Q{-sO * ci, cO * ci, si};
  return r * (c * P + s * Q);
}

inline double circular_rate(double gm, double r) { return std::sqrt(gm / (r * r * r)); }

// ---- frames ------------------------------------------------------------------------------------------------------------------------------

// right-handed orthonormal frame; z is the polar axis, x the longitude-zero direction
struct Frame { Vec3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1}; };

// x = the ICRF x axis projected on the equator (the ICRF y axis when it is parallel to the pole)
inline Frame frame_from_pole(Vec3 pole) {
  Frame f;
  f.z = normalize(pole);
  Vec3 xp = Vec3{1, 0, 0} - dot(Vec3{1, 0, 0}, f.z) * f.z;
  if (norm(xp) < 1e-9) xp = Vec3{0, 1, 0} - dot(Vec3{0, 1, 0}, f.z) * f.z;
  f.x = normalize(xp);
  f.y = cross(f.z, f.x);
  return f;
}

// the frame turned a fraction w of the way from a to b (spherical interpolation of the two orientations: orthonormal for every w)
inline Frame blend(const Frame& a, const Frame& b, double w) {
  if (w <= 0) return a;
  if (w >= 1) return b;
  const Vec3 e[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, fa[3] = {a.x, a.y, a.z}, fb[3] = {b.x, b.y, b.z};
  const Q q = slerp(from_bases(e, fa), from_bases(e, fb), w);
  return {rotate(q, e[0]), rotate(q, e[1]), rotate(q, e[2])};
}

// north pole of a body in ICRF: its IAU pole, else its parent's; the Sun and what hangs from it with no pole of its own use ecliptic north
inline Vec3 body_pole(int body, const time::Epoch& t) {
  const auto& cat = bodies::catalogue();
  for (int i = body; i >= 0 && cat[size_t(i)].parent >= 0; i = cat[size_t(i)].parent) {
    const int oi = orient::find(cat[size_t(i)].name);
    if (oi >= 0) return orient::body_to_icrf(oi, t).apply(Vec3{0, 0, 1});
  }
  return bodies::ecliptic_to_icrf(Vec3{0, 0, 1});
}

// 0 up to 0.1 x the body-Sun distance, 1 from 1 x: smoothstep in log distance. The Sun has no body-Sun distance: 0.
inline double system_weight(double distance, double body_sun_distance) {
  if (body_sun_distance <= 0 || distance <= 0.1 * body_sun_distance) return 0.0;
  if (distance >= body_sun_distance) return 1.0;
  const double u = std::clamp(std::log10(distance / body_sun_distance) + 1.0, 0.0, 1.0);
  return u * u * (3 - 2 * u);
}

// ---- the camera --------------------------------------------------------------------------------------------------------------------------

struct OrbitCamera {
  double distance = 1e7;      // m from the focus (the target; the displayed one also has log_off)
  double lon = 0, lat = 0;    // rad, in the frame: longitude from its x axis towards y, latitude from its equator towards z
  double yaw = 0, pitch = 0;  // free look away from the focus, rad: +yaw turns left, +pitch looks up
  Q q_off{};                  // settle: world rotation applied on top of the target view
  double log_off = 0;         // settle: log of displayed/true distance
  Vec3 great_circle{0, 0, 0}; // Keplerian mode: normal of the orbit being flown (ICRF); zero = start a new one from the current position
};

struct Pose {
  Vec3 rel;          // camera position relative to the focus, m
  cam::Basis basis;  // fwd, right, up in ICRF axes
};

constexpr double kSettleTau = 0.5;   // s of real time
constexpr double kSettleSnap = 1e-7; // below this (rad, or log ratio) the settle is dropped: far below one pixel

// unit vector from the focus towards the camera
inline Vec3 direction(const Frame& f, double lon, double lat) {
  const double cl = std::cos(lat);
  return cl * std::cos(lon) * f.x + cl * std::sin(lon) * f.y + std::sin(lat) * f.z;
}
inline Vec3 east(const Frame& f, double lon) { return -std::sin(lon) * f.x + std::cos(lon) * f.y; }
inline Vec3 north(const Frame& f, double lon, double lat) {
  return -std::sin(lat) * (std::cos(lon) * f.x + std::sin(lon) * f.y) + std::cos(lat) * f.z;
}

// free look: +yaw turns left about the up axis, +pitch looks up about the right axis
inline void apply_free_look(cam::Basis& b, double yaw, double pitch) {
  if (yaw == 0.0 && pitch == 0.0) return;
  const Q qy = from_axis_angle(b.up, yaw);
  b.fwd = rotate(qy, b.fwd);
  b.right = rotate(qy, b.right);
  const Q qp = from_axis_angle(b.right, pitch);
  b.fwd = rotate(qp, b.fwd);
  b.up = rotate(qp, b.up);
}

// view without the settle offset: looking at the focus, up = north (towards increasing latitude), right = east; right x up = -fwd
inline cam::Basis target_basis(const OrbitCamera& c, const Frame& f) {
  cam::Basis b;
  b.fwd = -1.0 * direction(f, c.lon, c.lat);
  b.right = east(f, c.lon);
  b.up = north(f, c.lon, c.lat);
  apply_free_look(b, c.yaw, c.pitch);
  return b;
}

inline Pose pose(const OrbitCamera& c, const Frame& f) {
  Pose p;
  p.basis = target_basis(c, f);
  p.rel = (c.distance * std::exp(c.log_off)) * direction(f, c.lon, c.lat);
  if (c.q_off.w != 1.0) {
    p.basis.fwd = rotate(c.q_off, p.basis.fwd);
    p.basis.right = rotate(c.q_off, p.basis.right);
    p.basis.up = rotate(c.q_off, p.basis.up);
  }
  return p;
}

// put the camera on the given direction (any length) from the focus; the longitude is kept at a pole, where it is undefined
inline void set_direction(OrbitCamera& c, const Frame& f, Vec3 v) {
  const Vec3 u = normalize(v);
  const double x = dot(u, f.x), y = dot(u, f.y), z = std::clamp(dot(u, f.z), -1.0, 1.0);
  c.lat = std::asin(z);
  if (std::hypot(x, y) > 1e-12) c.lon = std::atan2(y, x);
  c.great_circle = {0, 0, 0};
}

inline double wrap_lon(double lon) { return std::remainder(lon, 2 * kPi); }

// grab the planet: `right` and `down` are the angles (rad) the surface point under the cursor is dragged to the right and down, so the camera goes
// west and north-wards respectively. The latitude stops at exactly +-pi/2 and leaves at once the other way.
inline void drag(OrbitCamera& c, double right, double down) {
  c.lon = wrap_lon(c.lon - right);
  c.lat = std::clamp(c.lat + down, -kHalfPi, kHalfPi);
  c.great_circle = {0, 0, 0};
}

inline void zoom(OrbitCamera& c, double factor, double min_m, double max_m) { c.distance = std::clamp(c.distance * factor, min_m, max_m); }

// Steady orbit: the longitude advances at a fixed angular rate in real time (rad/s), at constant latitude, whatever the distance
inline void advance_orbit_steady(OrbitCamera& c, double rate_rad_s, double dt_real) {
  if (rate_rad_s == 0.0 || dt_real == 0.0) return;
  c.lon = wrap_lon(c.lon + rate_rad_s * dt_real);
  c.great_circle = {0, 0, 0};
}

// Keplerian orbit: a great circle about the focus, flown at sqrt(GM/r^3) in simulated time, heading east from where it starts (the start is then
// its highest point, so |latitude| never exceeds it). A drag or set_direction ends it; the next call starts a new circle from the new position.
inline void advance_orbit_kepler(OrbitCamera& c, const Frame& f, double gm, double dt_sim) {
  if (dt_sim == 0.0) return;
  Vec3 d = direction(f, c.lon, c.lat);
  if (norm(c.great_circle) < 0.5) c.great_circle = normalize(cross(d, east(f, c.lon)));
  const Vec3 n = c.great_circle;
  d = rotate(from_axis_angle(n, circular_rate(gm, c.distance) * dt_sim), d);
  d = normalize(d - dot(d, n) * n);  // stay on the circle however many steps have been taken
  c.lat = std::asin(std::clamp(dot(d, f.z), -1.0, 1.0));
  const double x = dot(d, f.x), y = dot(d, f.y);
  if (std::hypot(x, y) > 1e-12) c.lon = std::atan2(y, x);
}

// runs the settle offsets on wall-clock time
inline void settle(OrbitCamera& c, double dt_real) {
  if (dt_real > 0) {
    const double k = 1.0 - std::exp(-dt_real / kSettleTau);
    c.q_off = slerp(c.q_off, Q{}, k);
    c.log_off *= 1.0 - k;
  }
  if (std::abs(c.log_off) < kSettleSnap) c.log_off = 0;
  if (angle_between(c.q_off, Q{}) < kSettleSnap) c.q_off = Q{};
}

// Move to a new body keeping the displayed view: `before` is the pose that was on screen (relative to its focus; its length is the displayed
// distance), `c` already holds the new target direction. The displayed distance (in body radii) and orientation start from the old view.
inline void teleport(OrbitCamera& c, const Pose& before, double radius_old, double new_distance, double radius_new, const Frame& f) {
  const double d_radii = norm(before.rel) / radius_old;
  c.distance = new_distance;
  c.log_off = std::log(d_radii / (new_distance / radius_new));
  c.q_off = Q{};
  const cam::Basis t = target_basis(c, f);
  const Vec3 e0[3] = {t.fwd, t.right, t.up}, e1[3] = {before.basis.fwd, before.basis.right, before.basis.up};
  c.q_off = from_bases(e0, e1);
}

// ---- the hop's departure -----------------------------------------------------------------------------------------------------------------

// The camera at distance r from the origin body along unit d will leave in direction `dir`. Rotate d about the body, along the great circle
// towards dir, by the smallest angle for which the outgoing ray misses the sphere of radius rho (inside rho: points away from the body).
inline Vec3 rotate_to_clear(Vec3 d, double r, double rho, Vec3 dir) {
  d = normalize(d);
  dir = normalize(dir);
  const double a0 = std::atan2(norm(cross(d, dir)), dot(d, dir));  // the ray hits the sphere iff a0 > pi - asin(rho/r) (and a0 > pi/2)
  const double limit = (rho >= r ? kHalfPi : kPi - std::asin(rho / r)) - 1e-7;
  if (a0 <= limit) return d;
  Vec3 axis = cross(d, dir);
  if (norm(axis) < 1e-12) axis = cross(d, std::abs(d.x) < 0.9 ? Vec3{1, 0, 0} : Vec3{0, 1, 0});  // dir = -d: any turn will do
  return normalize(rotate(from_axis_angle(axis, a0 - limit), d));
}

// ---- the hop's up ------------------------------------------------------------------------------------------------------------------------

// The axis the look swings about from the departure look towards the destination (a defined one when the destination is straight ahead or behind)
inline Vec3 swing_axis(Vec3 look0, Vec3 dest_dir, Vec3 up0) {
  Vec3 a = cross(look0, dest_dir);
  if (norm(a) < 1e-6) a = cross(look0, up0);
  return normalize(a);
}

// Image up during the hop, from state fixed at departure only (so it is the same wherever the hop is entered): the departure up carried
// about the swing axis by the (signed) angle the look has turned in that plane, then re-orthogonalised against the look. When the look turns about that axis it is
// exactly the no-roll transport; the director's small departures from that plane only tilt it by the same small amount.
inline Vec3 hop_up(Vec3 look0, Vec3 up0, Vec3 axis, Vec3 look_now) {
  const double th = std::atan2(dot(look_now, cross(axis, look0)), dot(look_now, look0));  // signed: the look may swing to either side of the departure look
  Vec3 u = rotate(from_axis_angle(axis, th), up0);
  u = u - dot(u, look_now) * look_now;
  return normalize(u);
}

// ---- mouse -------------------------------------------------------------------------------------------------------------------------------

// Radians of surface per pixel dragged. Near the planet the surface point at the disc centre follows the cursor: a pixel there spans
// (d/R - 1) * 2 tan(fov/2) / h of a radius. Capped so the whole window width is at most 180 degrees; in the system view (w = 1) it is that fixed angle.
inline double drag_scale(double distance_radii, double fov_y, int height_px, int width_px, double w) {
  const double cap = kPi / std::max(1, width_px);
  const double grab = std::max(0.0, distance_radii - 1.0) * 2.0 * std::tan(0.5 * fov_y) / std::max(1, height_px);
  return (1 - w) * std::min(grab, cap) + w * cap;
}

// Rotating the planet about its axis moves the point at the disc centre only cos(lat) as far: turn faster towards the poles, bounded
inline double lon_gain(double lat, double w) { return (1 - w) / std::max(std::cos(lat), 0.3) + w; }

// Inertia after releasing a drag: the last motion fades with a 0.3 s time constant; none if the cursor had been still for 100 ms
struct Glide {
  double vlon = 0, vlat = 0;  // rad/s of the camera
  double idle = 0;            // s since the last motion sample
  static constexpr double kTau = 0.3, kStill = 0.1;
  void sample(double dlon, double dlat, double dt) {
    idle = 0;
    if (dt <= 0) return;
    vlon = 0.5 * vlon + 0.5 * dlon / dt;
    vlat = 0.5 * vlat + 0.5 * dlat / dt;
  }
  void wait(double dt) { idle += dt; }
  void release() { if (idle >= kStill) vlon = vlat = 0; }
  void stop() { vlon = vlat = 0; idle = 0; }
  bool active() const { return vlon != 0 || vlat != 0; }
  void step(OrbitCamera& c, double dt) {
    if (!active() || dt <= 0) return;
    const double k = kTau * (1.0 - std::exp(-dt / kTau));  // exact integral of v exp(-t/tau) over the step
    c.lon = wrap_lon(c.lon + vlon * k);
    c.lat += vlat * k;
    if (c.lat >= kHalfPi || c.lat <= -kHalfPi) { c.lat = std::clamp(c.lat, -kHalfPi, kHalfPi); vlat = 0; }
    c.great_circle = {0, 0, 0};
    const double f = std::exp(-dt / kTau);
    vlon *= f; vlat *= f;
    if (std::abs(vlon) < 1e-4 && std::abs(vlat) < 1e-4) vlon = vlat = 0;
  }
};

// Cursor motion is only trusted when the window had focus on this frame and the one before, and the frame was not a hitch: otherwise the cursor
// may have jumped while nothing was being drawn
struct MotionGuard {
  bool was_focused = true;
  static constexpr double kMaxFrame = 0.25;
  bool accept(bool focused, double frame_dt) {
    const bool ok = focused && was_focused && frame_dt <= kMaxFrame;
    was_focused = focused;
    return ok;
  }
};

}  // namespace ohop::orbitcam
