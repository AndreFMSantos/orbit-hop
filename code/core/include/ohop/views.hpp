#pragma once
// The three named views (planet, planet and moons, solar system) as distances, and the small pure rules around them: how far to stand for a view to fit
// whatever the window shape, which view a distance is "in", how orbit lines fade between views, and what counts as a click. No state, no Vulkan, no ImGui.
#include <algorithm>
#include <cmath>
#include <vector>

#include "vec3.hpp"

namespace ohop::views {

enum class View { Planet, Moons, System };

constexpr double kPlanetRadii = 3.0;       // the planet view: the camera stands this many radii from the body's centre
constexpr double kFitMargin = 1.08;        // the extent of a view fits with this much air around it
constexpr double kTransitionSeconds = 1.0; // a view change eases log distance over this long
constexpr double kClickPx = 4.0;           // a press that moves further than this is a drag, not a click
constexpr double kMarkerPx = 4.0;          // a body whose disc radius is under this gets a fixed-size marker
constexpr double kPickMinPx = 12.0;        // the smallest picking radius around a body
constexpr double kFadeHalfWidth = 0.35;    // orbit lines fade over +-this much of ln(distance) about the boundary between two views

inline const char* name(View v) { return v == View::Planet ? "Planet" : v == View::Moons ? "Moons" : "System"; }

// Distance from the focus at which a sphere of radius `extent_m` about it fits the window whatever its shape: the limiting half-angle is the
// smaller of the vertical one (fov_y / 2) and the horizontal one (from the aspect ratio w / h).
inline double fit_distance(double extent_m, double fov_y, double aspect) {
  const double half_v = 0.5 * fov_y, half_h = std::atan(std::tan(half_v) * std::max(aspect, 1e-3));
  return kFitMargin * extent_m / std::sin(std::min(half_v, half_h));
}

inline double smoothstep(double u) { u = std::clamp(u, 0.0, 1.0); return u * u * (3 - 2 * u); }

// Distance at which points (relative to the focus) fit the window from a camera at latitude `lat` of the frame (fx, fy, fz = x, y and polar axes), whatever
// the longitude: the worst over the longitudes. The camera looks at the focus with image up = north, right = east; with u the direction to the camera,
// a point p is at depth d - p.u and offset (x, y) = (p.right, p.up), so it is inside the window with margin m when
// d >= p.u + m max(|x| / tan(half_h), |y| / tan(half_v)): exact, perspective included (the nearer half of an orbit looks bigger). With margin 1 the
// worst point touches the window edge. This is the tight fit of an orbit disc; fit_distance is the bounding-sphere fit.
inline double fit_points(const std::vector<Vec3>& pts, Vec3 fx, Vec3 fy, Vec3 fz, double lat, double fov_y, double aspect, double margin = kFitMargin, int lon_steps = 90) {
  const double tv = std::tan(0.5 * fov_y), th = tv * std::max(aspect, 1e-3);
  const double cl = std::cos(lat), sl = std::sin(lat);
  double need = 0;
  for (int k = 0; k < lon_steps; ++k) {
    const double lon = 2 * 3.14159265358979323846 * k / lon_steps, c = std::cos(lon), s = std::sin(lon);
    const Vec3 u = cl * c * fx + cl * s * fy + sl * fz, right = -s * fx + c * fy, up = -sl * (c * fx + s * fy) + cl * fz;
    for (const Vec3& p : pts) need = std::max(need, dot(p, u) + margin * std::max(std::abs(dot(p, right)) / th, std::abs(dot(p, up)) / tv));
  }
  return need;
}

// The view transition: log distance from `from` to `to` (metres), at fraction u of the time. Smoothstep in log space: monotonic, zero speed at both ends.
inline double eased_distance(double from, double to, double u) { return std::exp(std::log(from) + smoothstep(u) * (std::log(to) - std::log(from))); }

// The distances of the three views for one focus; moons <= 0: the body has no moons (there is no Moons view)
struct Distances { double planet = 0, moons = 0, system = 0; };

// The ln(distance) of the boundaries between views (geometric means of the neighbouring view distances)
inline double boundary_planet_moons(const Distances& v) { return 0.5 * std::log((v.moons > 0 ? v.moons : v.system) * v.planet); }
inline double boundary_moons_system(const Distances& v) { return v.moons > 0 ? 0.5 * std::log(v.moons * v.system) : boundary_planet_moons(v); }

// The view whose distance a camera at d is nearest to, in log distance
inline View classify(double d, const Distances& v) {
  const double l = std::log(d);
  if (l < boundary_planet_moons(v)) return View::Planet;
  return l < boundary_moons_system(v) ? View::Moons : View::System;
}

// How much of each orbit-line set to show at distance d: 0..1, continuous in d. Each set belongs to one view and fades in and out about the boundaries
// (so it is fully on in its own view, off in the others, and half-way at the boundary): no popping when the zoom crosses it.
struct LineFade { double moons = 0, system = 0; };
inline LineFade line_fade(double d, const Distances& v) {
  const double l = std::log(d), hw = kFadeHalfWidth;
  auto up = [&](double boundary) { return smoothstep((l - boundary + hw) / (2 * hw)); };
  LineFade f;
  f.system = up(boundary_moons_system(v));
  f.moons = v.moons > 0 ? up(boundary_planet_moons(v)) * (1 - f.system) : 0.0;
  return f;
}

// A click is a press and release that did not wander over kClickPx, and did not start over the UI
struct ClickTracker {
  bool armed = false, wandered = false;
  double x0 = 0, y0 = 0, tol = kClickPx;  // tol: the wander allowed, in the units of the coordinates (scale kClickPx by the content scale)
  void press(double x, double y, bool over_ui) { armed = !over_ui; wandered = false; x0 = x; y0 = y; }
  void move(double x, double y) { if (armed && std::hypot(x - x0, y - y0) > tol) wandered = true; }
  void cancel() { armed = false; }  // the window lost focus with the button down: whatever follows is not a click
  bool release(double x, double y) { move(x, y); const bool click = armed && !wandered; armed = false; return click; }
};

}  // namespace ohop::views
