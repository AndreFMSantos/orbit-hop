#pragma once
// Orbit lines and body labels drawn over the scene by ImGui (P3). All geometry is camera-relative in double. Positions are GEOMETRIC (the
// light-time retardation arrives with the journey in P4), and orbit lines are the osculating ellipses at the current instant.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "ohop/camera.hpp"
#include "ohop/lighttime.hpp"
#include "ohop/orbit_conic.hpp"
#include "ohop/orbit_line.hpp"
#include "ohop/views.hpp"
#include "session.hpp"

namespace ohop {

struct OverlayPoint { float x = 0, y = 0; bool ok = false; };
struct OverlayLine { std::vector<OverlayPoint> pts; unsigned rgba = 0; bool dashed = false; };  // dashed lines arrive already cut into dashes  // ok = false breaks the polyline
// One body on screen. radius_px is its disc as drawn; under views::kMarkerPx it is `marker`: the window draws a fixed-size ring there, whatever the zoom.
// show_text: the label survived the overlap test (a dropped label keeps its marker). The own body has neither flag unless it is a marker in the Moons or
// System view; it is still listed, so that a click on it is taken. dist: metres from the camera to the drawn (retarded) position.
struct OverlayLabel {
  float x = 0, y = 0, radius_px = 0;
  std::string text;
  int body = -1;
  bool marker = false, show_text = true;
  float dist = 0;
  float tx = 0, ty = 0, tw = 0, th = 0;  // where the text goes (its box, top left and size; framebuffer pixels), set when show_text: right of the marker, else left, above, below
};
// What-if: where a body whose orbit line is drawn would really be (on the dashed line); drawn as a hollow marker
struct OverlayGhost { float x = 0, y = 0; int body = -1; unsigned rgba = 0; };
struct Overlay {
  std::vector<OverlayGhost> ghosts;
  std::vector<OverlayLine> lines;
  std::vector<OverlayLabel> labels;
  int lines_built = 0;  // orbit conics that were built this frame (0 when no line is shown: the line code does not run then)
  // The body under a click at (x, y), framebuffer pixels, or -1. Every body is taken at least views::kPickMinPx wide (and a resolved disc by its own pixel
  // radius); where several are under the cursor, the one nearest the camera wins, then the one nearest the cursor.
  int pick(float x, float y, float min_radius = float(views::kPickMinPx)) const {
    int best = -1;
    float best_dist = 0, best_d2 = 0;
    for (const OverlayLabel& l : labels) {
      if (l.body < 0) continue;
      const float dx = x - l.x, dy = y - l.y, d2 = dx * dx + dy * dy, r = std::max(min_radius, l.radius_px);
      if (d2 > r * r) continue;
      if (best < 0 || l.dist < best_dist || (l.dist == best_dist && d2 < best_d2)) { best = l.body; best_dist = l.dist; best_d2 = d2; }
    }
    return best;
  }
};

// Auto: the view picks the lines (none in the planet view, the moons' orbits in the Moons view, the planets' in the System view), faded across the zoom.
// Flags: the explicit moons / own / planets switches below (the tests measure every line that way). Off: none.
enum class OrbitLines { Auto, Off, Flags };

struct OverlayOptions {
  OrbitLines show = OrbitLines::Auto;
  bool moons = true;      // Flags: orbits of the bodies that circle the current one
  bool own = true;        // Flags: the current body's own orbit around its parent
  bool planets = false;   // Flags: heliocentric orbits of the planets
  bool labels = true;
  bool dashes = true;     // cut the real (what-if) orbit into dashes; off for measuring
  float marker_px = float(views::kMarkerPx);  // a body under this radius gets a marker: the same units as char_px (scale both by the content scale)
  float char_px = 7;      // width of one character of the label font, for the overlap test (framebuffer pixels)
  float line_px = 18;     // height of a label
};

inline std::string age_text(double s) {  // light travel time, readable
  char b[32];
  if (s < 90) std::snprintf(b, sizeof b, "%.0f s", s);
  else if (s < 5400) std::snprintf(b, sizeof b, "%.0f min", s / 60);
  else if (s < 86400) std::snprintf(b, sizeof b, "%.1f h", s / 3600);
  else std::snprintf(b, sizeof b, "%.1f days", s / 86400);
  return b;
}

inline std::string distance_text(double m) { return distance_text_m(m); }

// ---- orbit lines (the geometry is core/orbit_line.hpp; this part hides what the focus body covers, clips to the window and dashes) ----------------

constexpr float kDashOn = 9, kDashOff = 6;  // px
constexpr unsigned kMoonLine = 0xC0FFB060u, kOwnLine = 0xC070D070u, kPlanetLine = 0x60A0A0A0u;  // ABGR: light blue moons, green own orbit, grey planets

// Visible part of a camera-relative segment, clipped to the window grown by one window size (Liang-Barsky): lines that run past the camera project
// to enormous coordinates, which the 2D drawing code must never see.
inline bool clip_to_window(float& x0, float& y0, float& x1, float& y1, int w, int h) {
  const double lo_x = -double(w), hi_x = 2.0 * w, lo_y = -double(h), hi_y = 2.0 * h;
  double t0 = 0, t1 = 1;
  const double dx = double(x1) - x0, dy = double(y1) - y0;
  const double p[4] = {-dx, dx, -dy, dy}, q[4] = {x0 - lo_x, hi_x - x0, y0 - lo_y, hi_y - y0};
  for (int k = 0; k < 4; ++k) {
    if (p[k] == 0) { if (q[k] < 0) return false; continue; }
    const double r = q[k] / p[k];
    if (p[k] < 0) { if (r > t1) return false; t0 = std::max(t0, r); }
    else { if (r < t0) return false; t1 = std::min(t1, r); }
  }
  const double ax = x0, ay = y0;
  x0 = float(ax + t0 * dx); y0 = float(ay + t0 * dy);
  x1 = float(ax + t1 * dx); y1 = float(ay + t1 * dy);
  return true;
}

// Appends the polyline `pts` (camera-relative metres, from orbit_line::build) to the overlay. The focus sphere (at the origin, radius R) hides what is behind it; the cut is solved on the limb, not at a vertex.
inline void add_polyline(Overlay& o, const std::vector<orbit_line::LinePoint>& pts, const cam::Basis& basis, Vec3 cam_rel, double R, double fov_y,
                         unsigned rgba, bool dashed, bool cut_dashes, int w, int h) {
  if (pts.size() < 2) return;
  const std::vector<orbit_line::LinePoint> cut = orbit_line::cut_behind_sphere(pts, cam_rel, R);  // exact on the limb (core, tested)
  auto proj = [&](Vec3 p, float& x, float& y) {
    double px, py;
    if (!cam::project(basis, p, fov_y, w, h, px, py)) return false;
    x = float(px); y = float(py);
    return true;
  };
  OverlayLine line;
  line.rgba = rgba;
  line.dashed = dashed;
  float carry = 0, prev_x = 0, prev_y = 0;  // dash phase, px along the line; end of the last segment
  bool have_prev = false;
  auto push = [&](float x, float y) { line.pts.push_back({x, y, true}); };
  auto brk = [&]() { if (!line.pts.empty() && line.pts.back().ok) line.pts.push_back({}); carry = 0; have_prev = false; };
  auto segment = [&](float ax, float ay, float bx, float by) {
    if (!clip_to_window(ax, ay, bx, by, w, h)) { brk(); return; }
    const bool joined = have_prev && prev_x == ax && prev_y == ay;
    if (!joined) brk();
    prev_x = bx; prev_y = by; have_prev = true;
    if (!dashed || !cut_dashes) {
      if (line.pts.empty() || !line.pts.back().ok) push(ax, ay);
      push(bx, by);
      return;
    }
    const float len = std::hypot(bx - ax, by - ay);
    float d = 0;
    while (d < len) {
      const float cyc = std::fmod(carry, kDashOn + kDashOff);
      const bool on = cyc < kDashOn;
      const float run = std::min(len - d, (on ? kDashOn : kDashOn + kDashOff) - cyc);
      if (on) {
        const float t0 = d / len, t1 = (d + run) / len;
        if (line.pts.empty() || !line.pts.back().ok) push(ax + (bx - ax) * t0, ay + (by - ay) * t0);
        push(ax + (bx - ax) * t1, ay + (by - ay) * t1);
      } else if (!line.pts.empty() && line.pts.back().ok) {
        line.pts.push_back({});
      }
      carry += run;
      d += run;
      if (run <= 0) break;
    }
  };
  for (size_t i = 1; i < cut.size(); ++i) {
    if (cut[i].start) continue;
    float ax, ay, bx, by;
    if (!proj(cut[i - 1].p, ax, ay) || !proj(cut[i].p, bx, by)) { brk(); continue; }
    segment(ax, ay, bx, by);
  }
  if (line.pts.size() > 1) o.lines.push_back(std::move(line));
}

// During the hop: where the origin and the destination APPEAR (retarded position, then aberration). No departure or arrival rings (removed in the redesign)
inline void hop_overlay(Overlay& o, const Session& s, int w, int h) {
  const auto& cat = bodies::catalogue();
  const Session::Observer ob = s.observer();
  const rel::Motion m{s.plan.dir, ob.eta};
  const double fov = s.fov_deg * M_PI / 180;
  auto place = [&](Vec3 d_rest, OverlayPoint& out) {
    const Vec3 d = s.aberration && m.eta != 0 ? rel::to_observer(normalize(d_rest), m) : normalize(d_rest);
    double px, py;
    if (!cam::project(ob.basis, d, fov, w, h, px, py)) return false;
    out = {float(px), float(py), true};
    return true;
  };
  auto retarded_pos = [&](int idx) {
    auto f = [&](const time::Epoch& e) { return bodies::position(idx, e); };
    return s.light_time ? lighttime::retarded(f, s.epoch, ob.pos).pos : f(s.epoch);
  };
  for (const int idx : {s.trip_from, s.trip_to}) {
    const Vec3 pb = retarded_pos(idx);
    OverlayPoint p;
    if (place(pb - ob.pos, p)) {
      const double dist = norm(pb - ob.pos);
      OverlayLabel l;
      l.x = p.x; l.y = p.y;
      l.radius_px = float(std::max(7.0, cam::focal_px(fov, h) * std::tan(std::asin(std::min(1.0, cat[size_t(idx)].radius / dist))) / std::max(1.0, 1.0)));
      l.text = display_name(cat[size_t(idx)].name) + "  " + distance_text(dist) + "  (as it was " + age_text(dist / lighttime::kC) + " ago)";
      o.labels.push_back(std::move(l));
    }
  }
}

// priority of a label when two would overlap: the selected body, the Sun, the planets, the moons (lower wins)
inline int label_class(const Session& s, int i) {
  const auto& cat = bodies::catalogue();
  return i == s.body ? 0 : i == 0 ? 1 : cat[size_t(i)].parent == 0 ? 2 : 3;
}

struct LabelBox {
  float x0, y0, x1, y1;
  bool overlaps(const LabelBox& q) const { return x0 < q.x1 && q.x0 < x1 && y0 < q.y1 && q.y0 < y1; }
};
// the four places a label's text can go, in the order they are tried: right, left, above, below the marker
inline std::array<LabelBox, 4> label_candidates(const OverlayLabel& l, const OverlayOptions& opt) {
  const float w = opt.char_px * float(l.text.size()), h = opt.line_px, g = std::max(8.0f, l.marker ? 8.0f : 0.0f);
  return {{{l.x + g, l.y - 0.5f * h, l.x + g + w, l.y + 0.5f * h},
           {l.x - g - w, l.y - 0.5f * h, l.x - g, l.y + 0.5f * h},
           {l.x - 0.5f * w, l.y - g - h, l.x + 0.5f * w, l.y - g},
           {l.x - 0.5f * w, l.y + g, l.x + 0.5f * w, l.y + g + h}}};
}

// Markers and labels of the bodies in view. Positions are where the scene DRAWS the body (the retarded position when light time is on), seen from the
// camera as drawn; a body hidden behind the focus body is left out.
inline void add_labels(Overlay& o, const Session& s, int w, int h, const OverlayOptions& opt, views::View view) {
  const auto& cat = bodies::catalogue();
  const orbitcam::Pose pose = s.pose();
  const Vec3 cp = s.focus_position() + pose.rel;
  const double fov = s.fov_deg * M_PI / 180, focal = cam::focal_px(fov, h);
  auto drawn = [&](int i) {
    auto at = [&](const time::Epoch& e) { return bodies::position(i, e); };
    return s.light_time ? lighttime::retarded(at, s.epoch, cp).pos : at(s.epoch);
  };
  const Vec3 focus_c = drawn(s.body);
  const double R_focus = s.current().radius;
  for (int i = 0; i < int(cat.size()); ++i) {
    const Vec3 pb = i == s.body ? focus_c : drawn(i), d = pb - cp;
    const double dist = norm(d);
    OverlayPoint p;
    double px, py;
    if (dist <= 0 || !cam::project(pose.basis, d, fov, w, h, px, py)) continue;
    if (view == views::View::System && cat[size_t(i)].parent > 0 && i != s.body) continue;  // a moon beside its planet is clutter at this scale (and not a click target either)
    if (i != s.body) {
      const cam::Hit hit = cam::ray_sphere(cp - focus_c, (1.0 / dist) * d, R_focus);
      if (hit.hit && hit.t < dist) continue;  // behind the focus body
    }
    if (px < -50 || py < -50 || px > w + 50 || py > h + 50) continue;
    OverlayLabel l;
    l.x = float(px); l.y = float(py); l.body = i; l.dist = float(dist);
    l.radius_px = float(focal * std::tan(std::asin(std::min(1.0, cat[size_t(i)].radius / dist))));
    l.marker = l.radius_px < opt.marker_px;
    l.text = display_name(cat[size_t(i)].name);  // the name alone: a distance from the camera would mean nothing to someone looking at the system
    if (i == s.body) {  // the own body is labelled only when it is too small to be seen, in the views that are not about it
      const bool own = view != views::View::Planet && l.marker;
      l.marker = own; l.show_text = own;
    }
    if (!opt.labels) l.show_text = false;
    o.labels.push_back(std::move(l));
  }
  // texts: in order of class (selected, Sun, planets, moons) each takes the first of the four sides of its marker (right, left, above, below) that is free of
  // the texts already placed; only when none is free is it dropped (the marker stays). So the Sun is never lost under a planet.
  std::vector<size_t> order;
  for (size_t k = 0; k < o.labels.size(); ++k) if (o.labels[k].show_text) order.push_back(k);
  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return label_class(s, o.labels[a].body) < label_class(s, o.labels[b].body); });
  std::vector<LabelBox> placed;
  for (const size_t k : order) {
    OverlayLabel& l = o.labels[k];
    bool done = false;
    for (const LabelBox& b : label_candidates(l, opt)) {
      bool clash = false;
      for (const LabelBox& q : placed) clash = clash || b.overlaps(q);
      if (clash) continue;
      placed.push_back(b); l.tx = b.x0; l.ty = b.y0; l.tw = b.x1 - b.x0; l.th = b.y1 - b.y0;
      done = true;
      break;
    }
    if (!done) l.show_text = false;
  }
}

inline unsigned scale_alpha(unsigned rgba, double k) {
  const unsigned a = unsigned(std::clamp(double(rgba >> 24) * k, 0.0, 255.0) + 0.5);
  return (rgba & 0x00FFFFFFu) | (a << 24);
}

// The view's distances for this focus, for the line fade and the classification
inline views::Distances view_distances(const Session& s, double aspect) {
  views::Distances v;
  v.planet = s.view_distance(views::View::Planet, aspect);
  v.moons = s.own_moons() ? s.view_distance(views::View::Moons, aspect) : 0.0;
  v.system = s.view_distance(views::View::System, aspect);
  return v;
}

inline Overlay build_overlay(const Session& s, int w, int h, const OverlayOptions& opt) {
  Overlay o;
  if (s.mode == Mode::Trip) { hop_overlay(o, s, w, h); return o; }
  if (s.mode != Mode::Orbit) return o;
  const auto& cat = bodies::catalogue();
  const double aspect = double(w) / std::max(1, h);
  const views::View view = s.current_view(aspect);
  // what to draw: Auto sets the strength of each set of lines from the actual distance; below 1 % nothing is built at all
  double a_moons = 0, a_planets = 0;
  bool flags = false;
  if (opt.show == OrbitLines::Flags) { flags = true; a_moons = 1; a_planets = 1; }
  else if (opt.show == OrbitLines::Auto && !s.hop_pending()) {  // none from the moment Travel is requested
    const views::LineFade f = views::line_fade(s.cam.distance * std::exp(s.cam.log_off), view_distances(s, aspect));
    a_moons = f.moons < 0.01 ? 0 : f.moons;
    a_planets = f.system < 0.01 ? 0 : f.system;
  }
  if (a_moons > 0 || a_planets > 0 || flags) {
    const orbitcam::Pose pose = s.body_pose();  // relative to the body's centre, like the orbit shapes below
    const kepler::State me = bodies::state(s.body, s.epoch);
    const double fov = s.fov_deg * M_PI / 180;
    // the osculating conic of body `idx` about `centre_idx`, recomputed from the instantaneous state every frame so the body is always ON the line.
    // What-if: the solid line uses the N-body state with the scaled GM (the integrator's own); the dashed one is the real orbit, from the reference
    // ephemeris with the real GM, hung on the same (N-body) centre body so the two are comparable.
    // what-if: a hollow marker where the body really is (on the dashed line), unless it is out of the window or behind the focus body
    auto ghost = [&](Vec3 q, int idx, unsigned rgba) {
      double gx, gy;
      if (cam::project(pose.basis, q, fov, w, h, gx, gy) && gx >= 0 && gy >= 0 && gx <= w && gy <= h) {
        const cam::Hit hit = cam::ray_sphere(pose.rel, (1.0 / norm(q)) * q, s.current().radius);
        if (!(hit.hit && hit.t < norm(q))) o.ghosts.push_back({float(gx), float(gy), idx, rgba});
      }
    };
    auto ring_about = [&](int idx, int centre_idx, unsigned rgba) {
      ++o.lines_built;
      const double scale_i = s.whatif() ? s.mass_scale[size_t(idx)] : 1.0, scale_c = s.whatif() ? s.mass_scale[size_t(centre_idx)] : 1.0;
      const bool planet = centre_idx == 0 && cat[size_t(idx)].parent == 0;
      if (!planet) {  // a moon about its planet: the exact osculating conic of the instantaneous state (the body is on the line, to the pixel)
        const kepler::State a = bodies::state(idx, s.epoch), c = bodies::state(centre_idx, s.epoch);
        const Vec3 centre = c.r - me.r;  // origin = the current body
        auto add = [&](const kepler::State& rel_a, const kepler::State& rel_c, double gm, unsigned col, bool dashed) {
          const kepler::OrbitShape sh = kepler::orbit_shape(rel_a.r - rel_c.r, rel_a.v - rel_c.v, gm);
          if (!sh.valid) return;
          const double E = orbit_line::anchor_anomaly(sh, rel_a.r - rel_c.r);
          add_polyline(o, orbit_line::build(sh, centre, E, pose.rel, pose.basis, fov, w, h, 0.25, s.current().radius), pose.basis, pose.rel, s.current().radius, fov, col, dashed, opt.dashes, w, h);
        };
        add(a, c, cat[size_t(centre_idx)].gm * scale_c + cat[size_t(idx)].gm * scale_i, rgba, false);
        if (s.whatif()) {
          add(bodies::reference_state(idx, s.epoch), bodies::reference_state(centre_idx, s.epoch), cat[size_t(centre_idx)].gm + cat[size_t(idx)].gm, rgba, true);
          const Vec3 q = centre + (bodies::reference_state(idx, s.epoch).r - bodies::reference_state(centre_idx, s.epoch).r) - pose.rel;  // the real position, hung on the N-body centre like the dashed line
          ghost(q, idx, rgba);
        }
        return;
      }
      // A planet about the Sun: the smoothed conic (core/orbit_conic.hpp; the system barycentre about the barycentre of everything nearer the Sun), so the
      // line does not wobble with Charon or the Sun's reflex motion, yet passes through the body. The what-if solid line uses the N-body states with the scaled
      // masses; the dashed one the reference states with the real masses, hung on the same (N-body) focus so that the two are comparable.
      const auto cat_gm = [&](int j) { return cat[size_t(j)].gm; };
      const auto scaled_gm = [&](int j) { return cat[size_t(j)].gm * (s.whatif() ? s.mass_scale[size_t(j)] : 1.0); };
      const orbit_conic::Conic nb = orbit_conic::for_planet(idx, [&](int j) { return bodies::state(j, s.epoch); }, scaled_gm);
      const Vec3 focus = nb.focus - me.r;  // defined even when the scenario has left the planet on no bound orbit: the dashed line is still hung on it
      auto place = [&](const orbit_conic::Conic& cn, unsigned col, bool dashed) {
        const double E = orbit_line::anchor_anomaly(cn.shape, cn.anchor);
        add_polyline(o, orbit_line::build(cn.shape, focus + cn.shift, E, pose.rel, pose.basis, fov, w, h, 0.25, s.current().radius), pose.basis, pose.rel, s.current().radius, fov, col, dashed, opt.dashes, w, h);
      };
      if (nb.valid) place(nb, rgba, false);  // a planet the scenario has flung out has no ellipse of its own
      if (s.whatif()) {
        const orbit_conic::Conic ref = orbit_conic::for_planet(idx, [&](int j) { return bodies::reference_state(j, s.epoch); }, cat_gm);
        if (!ref.valid) return;
        place(ref, rgba, true);
        ghost(focus + ref.body_rel() - pose.rel, idx, rgba);
      }
    };
    if (flags) {
      if (opt.moons)
        for (int i = 0; i < int(cat.size()); ++i)
          if (cat[size_t(i)].parent == s.body && i != s.body) ring_about(i, s.body, kMoonLine);
      if (opt.own && s.current().parent >= 0 && !(opt.planets && s.current().parent == 0)) ring_about(s.body, s.current().parent, kOwnLine);
      if (opt.planets)  // the current body's own line is one of them
        for (int i = 1; i < int(cat.size()); ++i)
          if (cat[size_t(i)].parent == 0) ring_about(i, 0, i == s.body ? kOwnLine : kPlanetLine);
    } else {
      if (a_moons > 0) {  // the moons of the planet in focus
        const int planet = s.moon_host();
        for (int i = 0; i < int(cat.size()); ++i)
          if (planet > 0 && cat[size_t(i)].parent == planet) ring_about(i, planet, scale_alpha(kMoonLine, a_moons));
      }
      if (a_planets > 0)  // the planets, the focus body's own line (or its planet's) picked out
        for (int i = 1; i < int(cat.size()); ++i)
          if (cat[size_t(i)].parent == 0) ring_about(i, 0, scale_alpha(i == s.body || i == s.current().parent ? kOwnLine : kPlanetLine, a_planets));
    }
  }
  add_labels(o, s, w, h, opt, view);
  return o;
}

// ---- the cache: build_overlay costs about 3 ms at 2560x1440 (Jupiter, moons and planets), and a still scene (paused, camera orbit off or held, no drag)
// asks for the same overlay every frame. The cache keeps the last one and rebuilds only when an input changed. Everything that is not a continuous
// quantity must match exactly (window size, options, selection, view-relevant switches, the what-if run and its masses, hop pending). The continuous ones
// (camera angles and distance, field of view aside, and the epoch) may differ by what moves nothing on the screen by more than kTolPx: a tolerance in angle
// of kTolPx / (12 focal px) (12 = the parallax of an orbit point at a tenth of the camera distance, with room for the field edge), and in time of
// the epoch step at which the fastest body (50 km/s) moves kTolPx at a tenth of the camera distance. The overlay shown is then at most kTolPx stale.
constexpr double kOverlayTolPx = 0.05;

struct OverlayKey {
  Mode mode = Mode::Orbit;
  int w = 0, h = 0, body = -1;
  OverlayOptions opt;
  orbitcam::OrbitCamera cam;
  time::Epoch epoch;
  double fov_deg = 0, ui_inset = 0;
  bool hop_pending = false, light_time = false, whatif = false;
  unsigned long whatif_id = 0;
  int whatif_restarts = 0;
  std::vector<double> mass_scale;
};

inline bool same_options(const OverlayOptions& a, const OverlayOptions& b) {
  return a.show == b.show && a.moons == b.moons && a.own == b.own && a.planets == b.planets && a.labels == b.labels && a.dashes == b.dashes &&
         a.marker_px == b.marker_px && a.char_px == b.char_px && a.line_px == b.line_px;
}

inline OverlayKey overlay_key(const Session& s, int w, int h, const OverlayOptions& opt) {
  OverlayKey k;
  k.mode = s.mode; k.w = w; k.h = h; k.body = s.body; k.opt = opt; k.cam = s.cam; k.epoch = s.epoch; k.fov_deg = s.fov_deg; k.ui_inset = s.ui_inset;
  k.hop_pending = s.hop_pending(); k.light_time = s.light_time; k.whatif = s.whatif(); k.whatif_id = s.whatif_id(); k.whatif_restarts = s.whatif_restarts;
  if (k.whatif) k.mass_scale = s.mass_scale;
  return k;
}

// does a cached overlay built for `a` stand for `b` (to within kOverlayTolPx)?
inline bool overlay_key_matches(const OverlayKey& a, const OverlayKey& b) {
  if (a.mode != b.mode || a.w != b.w || a.h != b.h || a.body != b.body || !same_options(a.opt, b.opt) || a.fov_deg != b.fov_deg || a.ui_inset != b.ui_inset ||
      a.hop_pending != b.hop_pending || a.light_time != b.light_time || a.whatif != b.whatif || a.whatif_id != b.whatif_id || a.whatif_restarts != b.whatif_restarts ||
      a.mass_scale != b.mass_scale)
    return false;
  const double focal = cam::focal_px(a.fov_deg * 3.14159265358979323846 / 180, a.h);
  const double ang = kOverlayTolPx / (12.0 * focal);
  const orbitcam::OrbitCamera &p = a.cam, &q = b.cam;
  const double da = std::log(p.distance) + p.log_off, db = std::log(q.distance) + q.log_off;
  if (std::abs(p.lon - q.lon) > ang || std::abs(p.lat - q.lat) > ang || std::abs(p.yaw - q.yaw) > ang || std::abs(p.pitch - q.pitch) > ang || std::abs(da - db) > ang) return false;
  if (std::abs(p.q_off.w - q.q_off.w) > ang || std::abs(p.q_off.x - q.q_off.x) > ang || std::abs(p.q_off.y - q.q_off.y) > ang || std::abs(p.q_off.z - q.q_off.z) > ang) return false;
  if (p.great_circle.x != q.great_circle.x || p.great_circle.y != q.great_circle.y || p.great_circle.z != q.great_circle.z) return false;
  const double dist = std::exp(db), dt_tol = kOverlayTolPx * 0.1 * dist / (focal * 5e4);
  return std::abs(time::diff(a.epoch, b.epoch)) <= dt_tol;
}

struct OverlayCache {
  Overlay ov;
  OverlayKey key;
  bool valid = false;
  long hits = 0, misses = 0;
  // the overlay for this frame: the cached one when the inputs still stand for it, else a fresh build. The hop overlay (Trip) is cheap and never kept.
  const Overlay& get(const Session& s, int w, int h, const OverlayOptions& opt) {
    if (s.mode != Mode::Orbit) { valid = false; ov = build_overlay(s, w, h, opt); ++misses; return ov; }
    OverlayKey k = overlay_key(s, w, h, opt);
    if (valid && overlay_key_matches(key, k)) { ++hits; return ov; }
    ov = build_overlay(s, w, h, opt);
    key = std::move(k);
    valid = true;
    ++misses;
    return ov;
  }
};

}  // namespace ohop
