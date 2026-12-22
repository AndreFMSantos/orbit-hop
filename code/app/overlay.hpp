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
#include "ohop/landmarks.hpp"
#include "ohop/lighttime.hpp"
#include "ohop/orbit_conic.hpp"
#include "ohop/orbit_line.hpp"
#include "ohop/probes.hpp"
#include "ohop/views.hpp"
#include "session.hpp"

namespace ohop {

struct Overlay;
struct OverlayOptions;
inline void add_probes(Overlay& o, const Session& s, int w, int h, const OverlayOptions& opt);
inline void add_satellites(Overlay& o, const Session& s, int w, int h, const OverlayOptions& opt);
inline void add_landmarks(Overlay& o, const Session& s, int w, int h, const OverlayOptions& opt);

struct OverlayPoint { float x = 0, y = 0; bool ok = false; };
struct OverlayLine { std::vector<OverlayPoint> pts; unsigned rgba = 0; bool dashed = false; int probe = -1; };  // dashed lines arrive already cut into dashes  // ok = false breaks the polyline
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
// A deep-space probe or satellite on screen: a marker, until its 3D model is large enough to be drawn (resolved: the label stays, the marker goes);
// dist as in OverlayLabel
struct OverlayProbe {
  float x = 0, y = 0;
  int probe = -1;
  float dist = 0;
  std::string text;
  bool show_text = true;
  bool resolved = false;
  float tx = 0, ty = 0;
};
// is the model of this craft drawn at this distance (Session::fill_craft_ uses the same threshold)?
inline bool craft_resolved(std::string_view key, double dist, double fov, int h) {
  const craft::Model* m = craft::model(key);
  return m && m->bound / std::max(dist, 1e-3) * cam::focal_px(fov, h) >= kCraftMinPx;
}
struct Overlay {
  std::vector<OverlayProbe> probes;
  std::vector<OverlayProbe> sats;       // near-Earth satellites (ISS, Hubble), indexed in satellites::catalogue()
  std::vector<OverlayProbe> landmarks;  // surface missions (Moon, Mars, Venus, Titan), indexed in landmarks::catalogue()
  std::vector<OverlayLine> paths;       // probe & satellite trajectories
  std::vector<OverlayGhost> ghosts;
  std::vector<OverlayLine> lines;
  std::vector<OverlayLabel> labels;
  int lines_built = 0;  // orbit conics that were built this frame (0 when no line is shown: the line code does not run then)
  // The body under a click at (x, y), framebuffer pixels, or -1. Every body is taken at least views::kPickMinPx wide (and a resolved disc by its own pixel
  // radius); where several are under the cursor, the one nearest the camera wins, then the one nearest the cursor.
  // the probe marker under (x, y), or -1 (ask pick() first: a body under the same pixel wins)
  int pick_probe(float x, float y, float min_radius = float(views::kPickMinPx)) const {
    int best = -1;
    float best_d2 = min_radius * min_radius;
    for (const OverlayProbe& p : probes) {
      const float d2 = (x - p.x) * (x - p.x) + (y - p.y) * (y - p.y);
      if (d2 <= best_d2) { best = p.probe; best_d2 = d2; }
    }
    return best;
  }
  int pick_sat(float x, float y, float min_radius = float(views::kPickMinPx)) const {
    int best = -1;
    float best_d2 = min_radius * min_radius;
    for (const OverlayProbe& p : sats) {
      const float d2 = (x - p.x) * (x - p.x) + (y - p.y) * (y - p.y);
      if (d2 <= best_d2) { best = p.probe; best_d2 = d2; }
    }
    return best;
  }
  int pick_landmark(float x, float y, float min_radius = float(views::kPickMinPx)) const {
    int best = -1;
    float best_d2 = min_radius * min_radius;
    for (const OverlayProbe& p : landmarks) {
      const float d2 = (x - p.x) * (x - p.x) + (y - p.y) * (y - p.y);
      if (d2 <= best_d2) { best = p.probe; best_d2 = d2; }
    }
    return best;
  }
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
  bool probes = true;     // deep-space probe markers and paths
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

// ---- deep-space probes & LEO satellites ---------------------------------------------------------------------------------------------------
constexpr unsigned kProbeColour = 0xFF60D8FFu;  // ABGR: amber
constexpr unsigned kSatColour = 0xFFFFE070u;    // ABGR: sky-cyan
constexpr unsigned kLandmarkColour = 0xFF80F090u;  // ABGR: mint-green

// The path of a probe as barycentric points over its whole data (JWST: relative to the Earth, or it would just retrace the Earth's orbit), sampled once:
// 2 min within a day of a flyby, 3 h in the rest of the window, 10 days in cruise (Parker 6 h, JWST 1 day), finer in the first days after launch.
struct ProbePath { std::vector<double> t; std::vector<Vec3> r; };

inline bool probe_is_geocentric(int p) { return probes::catalogue()[size_t(p)].key == "jwst"; }

inline const ProbePath& probe_path(const probes::Probes& data, int p) {
  static const probes::Probes* built_for = nullptr;
  static std::array<ProbePath, 5> cache;
  if (built_for != &data) { cache = {}; built_for = &data; }
  ProbePath& path = cache[size_t(p)];
  if (!path.t.empty()) return path;
  const std::string_view key = probes::catalogue()[size_t(p)].key;
  const time::Epoch first = data.first(p), last = data.last(p);
  const double t0 = first.seconds(), t1 = last.seconds();
  const auto windows = data.flyby_windows(p);
  const int earth = bodies::find("earth");
  for (double t = t0;;) {
    const time::Epoch e{int64_t(std::floor(t)), t - std::floor(t)};
    kepler::State s;
    if (data.state(p, e, s)) {
      path.t.push_back(t);
      path.r.push_back(probe_is_geocentric(p) ? s.r - bodies::reference_state(earth, e).r : s.r);
    }
    if (t >= t1) break;
    // cruise: Parker's step grows with its distance from the Sun (it whips round perihelion), JWST's halo orbit needs 4 days, the rest 10
    double cruise = key == "jwst" ? 4 * 86400.0 : 10 * 86400.0;
    if (key == "parker" && !path.r.empty()) cruise = std::clamp(norm(path.r.back()) / bodies::kAu * 2 * 86400.0, 3 * 3600.0, 2 * 86400.0);
    double step = t - t0 < 3 * 86400 ? 1800.0 : t - t0 < 30 * 86400 ? 6 * 3600.0 : cruise;
    for (const auto& [a, b] : windows) {
      if (t >= a && t < b) step = std::min(step, b - a < 3 * 86400 ? 120.0 : 3 * 3600.0);
      else if (t < a) step = std::min(step, std::max(600.0, a - t));  // do not stride over the start of a window
    }
    t = std::min(t1, t + step);
  }
  return path;
}

// Where the four brightness bands of a path of n samples start: equal spans of TIME, because the sampling is far denser at flybys
inline std::array<size_t, 5> probe_band_cuts(const ProbePath& path, size_t n) {
  std::array<size_t, 5> c{0, 0, 0, 0, n};
  for (size_t b = 1; b < 4 && n > 0; ++b) {
    const double t = path.t.front() + (path.t[n - 1] - path.t.front()) * double(b) / 4.0;
    c[b] = size_t(std::lower_bound(path.t.begin(), path.t.begin() + std::ptrdiff_t(n), t) - path.t.begin());
  }
  return c;
}

inline Vec3 probe_seen_from(const probes::Probes& data, const Session& s, int p, Vec3 observer, time::Epoch& when, bool& ok) {
  kepler::State st;
  when = s.epoch;
  ok = data.state(p, s.epoch, st);
  if (!ok) return {};
  Vec3 r = st.r;
  for (int i = 0; s.light_time && i < 4; ++i) {  // probes move at < 1e-3 c: a few fixed-point steps are exact to metres
    const time::Epoch back = time::advance(s.epoch, -norm(r - observer) / lighttime::kC);
    if (!data.state(p, back, st)) break;  // light that left before the data starts: draw the first known place
    r = st.r;
    when = back;
  }
  return r;
}

inline std::string probe_text(int p, double metres_from_sun) {
  char b[96];
  std::snprintf(b, sizeof b, "%.*s  %.1f au", int(probes::catalogue()[size_t(p)].name.size()), probes::catalogue()[size_t(p)].name.data(), metres_from_sun / bodies::kAu);
  return b;
}

// Markers (and, in orbit, paths) of the probes that exist at the current date. Not in a what-if run: its planets are not where the probes met them.
inline void add_probes(Overlay& o, const Session& s, int w, int h, const OverlayOptions& opt) {
  const probes::Probes* data = probes::active();
  if (!data || !opt.probes || !s.show_probes || s.whatif()) return;
  const bool trip = s.mode == Mode::Trip;
  const Session::Observer ob = s.observer();
  const orbitcam::Pose pose = trip ? orbitcam::Pose{} : s.pose();
  const Vec3 cp = trip ? ob.pos : s.focus_position() + pose.rel;
  const cam::Basis basis = trip ? ob.basis : pose.basis;
  const rel::Motion motion{s.plan.dir, trip ? ob.eta : 0.0};
  const double fov = s.fov_deg * M_PI / 180;
  const Vec3 sun = bodies::position(0, s.epoch);
  const Vec3 centre = trip ? Vec3{} : bodies::position(s.body, s.epoch);
  const int earth = bodies::find("earth");
  for (int p = 0; p < int(probes::catalogue().size()); ++p) {
    time::Epoch when;
    bool ok = false;
    const Vec3 pos = probe_seen_from(*data, s, p, cp, when, ok);
    if (!ok) continue;
    Vec3 dir = normalize(pos - cp);
    if (trip && s.aberration && motion.eta != 0) dir = rel::to_observer(dir, motion);
    double px, py;
    const bool in_front = cam::project(basis, dir, fov, w, h, px, py);
    // the path up to the place drawn: in the System view, and close to the probe (a flyby seen from its planet)
    bool flyby = false;  // the date is inside a flyby window of this probe and the camera is on that scale: show the bend from close by
    if (!trip && norm(pos - centre) < 400 * s.current().radius)
      for (const auto& [a, b] : data->flyby_windows(p)) flyby = flyby || (when.seconds() >= a && when.seconds() <= b);
    if (!trip && (s.cam.distance > 0.5 * bodies::kAu || flyby)) {
      const ProbePath& path = probe_path(*data, p);
      const Vec3 anchor = probe_is_geocentric(p) ? bodies::position(earth, s.epoch) : Vec3{};
      const size_t n = size_t(std::upper_bound(path.t.begin(), path.t.end(), when.seconds()) - path.t.begin());
      constexpr int kBands = 4;  // older stretches fainter
      for (int band = 0; band < kBands; ++band) {
        const std::array<size_t, 5> cuts = probe_band_cuts(path, n);
        const size_t a = cuts[size_t(band)], b = cuts[size_t(band) + 1];
        std::vector<orbit_line::LinePoint> pts;
        const double min_angle = 3.0 / cam::focal_px(fov, h);  // points closer than 3 px to the last one add nothing
        const size_t end = std::min(n, b + 1);
        for (size_t k = a; k < end; ++k) {
          orbit_line::LinePoint lp;
          lp.p = anchor + path.r[k] - cp;  // camera-relative, as add_polyline wants
          if (!pts.empty() && k + 1 != end && norm(lp.p - pts.back().p) < min_angle * norm(lp.p)) continue;
          lp.start = pts.empty();
          pts.push_back(lp);
        }
        if (band == kBands - 1) {  // ends on the marker
          orbit_line::LinePoint lp;
          lp.p = pos - cp;
          lp.start = pts.empty();
          pts.push_back(lp);
        }
        const unsigned alpha = unsigned(60 + 45 * band);
        Overlay piece;
        // a focus body under 2 px hides nothing worth cutting out (and the exact cut costs more than the rest of the path)
        const bool tiny = s.current().radius * cam::focal_px(fov, h) < 2.0 * norm(cp - centre);
        add_polyline(piece, pts, basis, tiny ? Vec3{} : cp - centre, tiny ? 1.0 : s.current().radius, fov, (kProbeColour & 0x00FFFFFFu) | (alpha << 24), false, false, w, h);
        for (OverlayLine& line : piece.lines) { line.probe = p; o.paths.push_back(std::move(line)); }
      }
    }
    if (!in_front || px < 0 || py < 0 || px > w || py > h) continue;
    if (!trip) {
      const cam::Hit hit = cam::ray_sphere(cp - centre, dir, s.current().radius);
      if (hit.hit && hit.t < norm(pos - cp)) continue;  // behind the focus body
    }
    OverlayProbe m;
    m.x = float(px); m.y = float(py); m.probe = p; m.dist = float(norm(pos - cp));
    m.resolved = craft_resolved(probes::catalogue()[size_t(p)].key, m.dist, fov, h);
    m.text = probe_text(p, norm(pos - sun));
    m.show_text = opt.labels;
    m.tx = m.x + 8; m.ty = m.y - 0.5f * opt.line_px;
    // its text takes the first side that no body label and no other probe uses
    if (m.show_text) {
      OverlayLabel probe_label;
      probe_label.x = m.x; probe_label.y = m.y; probe_label.text = m.text; probe_label.marker = true;
      bool placed = false;
      for (const LabelBox& box : label_candidates(probe_label, opt)) {
        bool clash = false;
        for (const OverlayLabel& l : o.labels) clash = clash || (l.show_text && box.overlaps({l.tx, l.ty, l.tx + l.tw, l.ty + l.th}));
        for (const OverlayProbe& q : o.probes) clash = clash || (q.show_text && box.overlaps({q.tx, q.ty, q.tx + opt.char_px * float(q.text.size()), q.ty + opt.line_px}));
        if (!clash) { m.tx = box.x0; m.ty = box.y0; placed = true; break; }
      }
      m.show_text = placed;
    }
    o.probes.push_back(std::move(m));
  }
}

// Markers and 1-orbit rings of LEO satellites (ISS, Hubble) around Earth.
inline void add_satellites(Overlay& o, const Session& s, int w, int h, const OverlayOptions& opt) {
  const satellites::Satellites* sat = satellites::active();
  if (!sat || !opt.probes || !s.show_probes || s.whatif() || s.mode != Mode::Orbit) return;
  const int earth = bodies::find("earth");
  if (earth < 0) return;
  const orbitcam::Pose pose = s.pose();
  const Vec3 cp = s.focus_position() + pose.rel;
  const Vec3 earth_pos = bodies::position(earth, s.epoch);
  const double R_earth = bodies::catalogue()[size_t(earth)].radius;
  if (s.focus_sat < 0 && norm(cp - earth_pos) > 80.0 * R_earth) return;
  const double fov = s.fov_deg * M_PI / 180;
  for (int k = 0; k < int(satellites::catalogue().size()); ++k) {
    if (k == s.focus_sat && s.riding()) continue;  // the one we ride: its marker is the eye and its ring passes through it
    kepler::State st;
    if (!sat->state_barycentric(k, s.epoch, st)) continue;
    const double period = sat->period_seconds(k);
    constexpr int kSteps = 96;
    std::vector<orbit_line::LinePoint> pts;
    pts.reserve(kSteps + 1);
    for (int j = 0; j <= kSteps; ++j) {
      const double dt = (-0.5 + double(j) / kSteps) * period;
      kepler::State gs;
      if (!sat->state_geocentric(k, time::advance(s.epoch, dt), gs)) continue;
      orbit_line::LinePoint lp;
      lp.p = earth_pos + gs.r - cp;
      lp.start = pts.empty();
      pts.push_back(lp);
    }
    if (pts.size() >= 2) {
      Overlay piece;
      add_polyline(piece, pts, pose.basis, cp - earth_pos, R_earth, fov, (kSatColour & 0x00FFFFFFu) | (0xB0u << 24), false, false, w, h);
      for (OverlayLine& line : piece.lines) o.paths.push_back(std::move(line));
    }
    const Vec3 d = st.r - cp;
    const double dist = norm(d);
    double px = 0, py = 0;
    if (dist <= 0 || !cam::project(pose.basis, d, fov, w, h, px, py)) continue;
    if (px < 0 || py < 0 || px > w || py > h) continue;
    const Vec3 dir = (1.0 / dist) * d;
    const cam::Hit hit = cam::ray_sphere(cp - earth_pos, dir, R_earth);
    if (hit.hit && hit.t < dist) continue;
    const double alt_km = std::max(0.0, (norm(st.r - earth_pos) - R_earth) / 1000.0);
    const std::string_view short_name = satellites::catalogue()[size_t(k)].key == "iss" ? "ISS" : "Hubble";
    char buf[48];
    std::snprintf(buf, sizeof buf, "%.*s  %.0f km", int(short_name.size()), short_name.data(), alt_km);
    OverlayProbe m;
    m.x = float(px); m.y = float(py); m.probe = k; m.dist = float(dist);
    m.resolved = craft_resolved(satellites::catalogue()[size_t(k)].key, dist, fov, h);
    m.text = buf;
    m.show_text = opt.labels;
    m.tx = m.x + 8; m.ty = m.y - 0.5f * opt.line_px;
    if (m.show_text) {
      OverlayLabel sat_label;
      sat_label.x = m.x; sat_label.y = m.y; sat_label.text = m.text; sat_label.marker = true;
      bool placed = false;
      for (const LabelBox& box : label_candidates(sat_label, opt)) {
        bool clash = false;
        for (const OverlayLabel& l : o.labels) clash = clash || (l.show_text && box.overlaps({l.tx, l.ty, l.tx + l.tw, l.ty + l.th}));
        for (const OverlayProbe& q : o.probes) clash = clash || (q.show_text && box.overlaps({q.tx, q.ty, q.tx + opt.char_px * float(q.text.size()), q.ty + opt.line_px}));
        for (const OverlayProbe& q : o.sats) clash = clash || (q.show_text && box.overlaps({q.tx, q.ty, q.tx + opt.char_px * float(q.text.size()), q.ty + opt.line_px}));
        if (!clash) { m.tx = box.x0; m.ty = box.y0; placed = true; break; }
      }
      m.show_text = placed;
    }
    o.sats.push_back(std::move(m));
  }
}

// Historic and active surface missions (Moon, Mars, Venus, Titan) drawn when the body disc is well-resolved on screen.
inline void add_landmarks(Overlay& o, const Session& s, int w, int h, const OverlayOptions& opt) {
  if (s.mode != Mode::Orbit || !opt.labels || !s.show_landmarks || s.whatif()) return;
  const orbitcam::Pose pose = s.pose();
  const Vec3 cp = s.focus_position() + pose.rel;
  const double fov = s.fov_deg * M_PI / 180, focal = cam::focal_px(fov, h);
  const auto& lcat = landmarks::catalogue();
  const auto& bcat = bodies::catalogue();
  for (int idx = 0; idx < int(lcat.size()); ++idx) {
    if (!landmarks::exists_at(idx, s.epoch)) continue;
    const int b_idx = bodies::find(lcat[size_t(idx)].body);
    if (b_idx < 0) continue;
    const double R = bcat[size_t(b_idx)].radius;
    auto at = [&](const time::Epoch& e) { return bodies::position(b_idx, e); };
    const lighttime::Retarded ret = s.light_time ? lighttime::retarded(at, s.epoch, cp) : lighttime::Retarded{0.0, at(s.epoch), 0};
    const Vec3 body_pos = ret.pos;
    const time::Epoch tb = s.light_time ? time::advance(s.epoch, -ret.tau) : s.epoch;
    const double body_dist = norm(body_pos - cp);
    if (body_dist <= R) continue;
    const double px_r = R / body_dist * focal;
    if (px_r < 45.0) continue;
    Vec3 n_icrf;
    if (!landmarks::surface_normal_icrf(idx, tb, n_icrf)) continue;
    const Vec3 pos = body_pos + R * n_icrf;
    const Vec3 d = pos - cp;
    const double dist = norm(d);
    if (dist <= 0 || dot(n_icrf, (-1.0 / dist) * d) <= 0.05) continue;  // behind horizon
    double px = 0, py = 0;
    if (!cam::project(pose.basis, d, fov, w, h, px, py)) continue;
    if (px < 0 || py < 0 || px > w || py > h) continue;
    OverlayProbe m;
    m.x = float(px); m.y = float(py); m.probe = idx; m.dist = float(dist);
    m.text = std::string(lcat[size_t(idx)].name);
    m.show_text = true;
    m.tx = m.x + 8; m.ty = m.y - 0.5f * opt.line_px;
    OverlayLabel lm_label;
    lm_label.x = m.x; lm_label.y = m.y; lm_label.text = m.text; lm_label.marker = true;
    bool placed = false;
    for (const LabelBox& box : label_candidates(lm_label, opt)) {
      bool clash = false;
      for (const OverlayLabel& l : o.labels) clash = clash || (l.show_text && box.overlaps({l.tx, l.ty, l.tx + l.tw, l.ty + l.th}));
      for (const OverlayProbe& q : o.probes) clash = clash || (q.show_text && box.overlaps({q.tx, q.ty, q.tx + opt.char_px * float(q.text.size()), q.ty + opt.line_px}));
      for (const OverlayProbe& q : o.sats) clash = clash || (q.show_text && box.overlaps({q.tx, q.ty, q.tx + opt.char_px * float(q.text.size()), q.ty + opt.line_px}));
      for (const OverlayProbe& q : o.landmarks) clash = clash || (q.show_text && box.overlaps({q.tx, q.ty, q.tx + opt.char_px * float(q.text.size()), q.ty + opt.line_px}));
      if (!clash) { m.tx = box.x0; m.ty = box.y0; placed = true; break; }
    }
    m.show_text = placed;
    o.landmarks.push_back(std::move(m));
  }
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
    if (!s.shown(i)) continue;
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
  if (s.mode == Mode::Trip) { hop_overlay(o, s, w, h); add_probes(o, s, w, h, opt); return o; }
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
    const orbitcam::Pose pose = s.body_pose();  // relative to the focus centre (body_position()), like the orbit shapes below
    const Vec3 origin = s.body_position();
    const bool on_probe = s.focus_probe >= 0 || s.focus_sat >= 0;
    const double R_occl = on_probe ? 0.0 : s.current().radius;
    const double fov = s.fov_deg * M_PI / 180;
    // the osculating conic of body `idx` about `centre_idx`, recomputed from the instantaneous state every frame so the body is always ON the line.
    // What-if: the solid line uses the N-body state with the scaled GM (the integrator's own); the dashed one is the real orbit, from the reference
    // ephemeris with the real GM, hung on the same (N-body) centre body so the two are comparable.
    // what-if: a hollow marker where the body really is (on the dashed line), unless it is out of the window or behind the focus body
    auto ghost = [&](Vec3 q, int idx, unsigned rgba) {
      double gx, gy;
      if (cam::project(pose.basis, q, fov, w, h, gx, gy) && gx >= 0 && gy >= 0 && gx <= w && gy <= h) {
        const cam::Hit hit = R_occl > 0 ? cam::ray_sphere(pose.rel, (1.0 / norm(q)) * q, R_occl) : cam::Hit{};
        if (!(hit.hit && hit.t < norm(q))) o.ghosts.push_back({float(gx), float(gy), idx, rgba});
      }
    };
    auto ring_about = [&](int idx, int centre_idx, unsigned rgba) {
      ++o.lines_built;
      const double scale_i = s.whatif() ? s.mass_scale[size_t(idx)] : 1.0, scale_c = s.whatif() ? s.mass_scale[size_t(centre_idx)] : 1.0;
      const bool planet = centre_idx == 0 && cat[size_t(idx)].parent == 0;
      if (!planet) {  // a moon about its planet: the exact osculating conic of the instantaneous state (the body is on the line, to the pixel)
        const kepler::State a = bodies::state(idx, s.epoch), c = bodies::state(centre_idx, s.epoch);
        const Vec3 centre = c.r - origin;  // origin = body_position()
        auto add = [&](const kepler::State& rel_a, const kepler::State& rel_c, double gm, unsigned col, bool dashed) {
          const kepler::OrbitShape sh = kepler::orbit_shape(rel_a.r - rel_c.r, rel_a.v - rel_c.v, gm);
          if (!sh.valid) return;
          const double E = orbit_line::anchor_anomaly(sh, rel_a.r - rel_c.r);
          add_polyline(o, orbit_line::build(sh, centre, E, pose.rel, pose.basis, fov, w, h, 0.25, R_occl), pose.basis, pose.rel, R_occl, fov, col, dashed, opt.dashes, w, h);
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
      const Vec3 focus = nb.focus - origin;  // defined even when the scenario has left the planet on no bound orbit: the dashed line is still hung on it
      auto place = [&](const orbit_conic::Conic& cn, unsigned col, bool dashed) {
        const double E = orbit_line::anchor_anomaly(cn.shape, cn.anchor);
        add_polyline(o, orbit_line::build(cn.shape, focus + cn.shift, E, pose.rel, pose.basis, fov, w, h, 0.25, R_occl), pose.basis, pose.rel, R_occl, fov, col, dashed, opt.dashes, w, h);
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
      if (opt.moons && !on_probe)
        for (int i = 0; i < int(cat.size()); ++i)
          if (cat[size_t(i)].parent == s.body && i != s.body && s.shown(i)) ring_about(i, s.body, kMoonLine);
      if (opt.own && !on_probe && s.current().parent >= 0 && !(opt.planets && s.current().parent == 0)) ring_about(s.body, s.current().parent, kOwnLine);
      if (opt.planets)  // the current body's own line is one of them
        for (int i = 1; i < int(cat.size()); ++i)
          if (cat[size_t(i)].parent == 0) ring_about(i, 0, !on_probe && i == s.body ? kOwnLine : kPlanetLine);
    } else {
      if (a_moons > 0 && !on_probe) {  // the moons of the planet in focus
        const int planet = s.moon_host();
        for (int i = 0; i < int(cat.size()); ++i)
          if (planet > 0 && cat[size_t(i)].parent == planet && s.shown(i)) ring_about(i, planet, scale_alpha(kMoonLine, a_moons));
      }
      if (a_planets > 0)  // the planets, the focus body's own line (or its planet's) picked out
        for (int i = 1; i < int(cat.size()); ++i)
          if (cat[size_t(i)].parent == 0) ring_about(i, 0, scale_alpha(!on_probe && (i == s.body || i == s.current().parent) ? kOwnLine : kPlanetLine, a_planets));
    }
  }
  add_labels(o, s, w, h, opt, view);
  add_probes(o, s, w, h, opt);
  add_satellites(o, s, w, h, opt);
  add_landmarks(o, s, w, h, opt);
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
  int w = 0, h = 0, body = -1, focus_probe = -1, focus_sat = -1;
  OverlayOptions opt;
  orbitcam::OrbitCamera cam;
  time::Epoch epoch;
  time::Epoch sat_tle_epoch{};
  double fov_deg = 0, ui_inset = 0;
  bool hop_pending = false, light_time = false, whatif = false, show_probes = false, show_landmarks = true;
  const probes::Probes* probe_data = nullptr;
  const satellites::Satellites* sat_data = nullptr;
  unsigned long whatif_id = 0;
  int whatif_restarts = 0;
  std::vector<double> mass_scale;
};

inline bool same_options(const OverlayOptions& a, const OverlayOptions& b) {
  return a.show == b.show && a.moons == b.moons && a.own == b.own && a.planets == b.planets && a.labels == b.labels && a.probes == b.probes && a.dashes == b.dashes &&
         a.marker_px == b.marker_px && a.char_px == b.char_px && a.line_px == b.line_px;
}

inline OverlayKey overlay_key(const Session& s, int w, int h, const OverlayOptions& opt) {
  OverlayKey k;
  k.mode = s.mode; k.w = w; k.h = h; k.body = s.body; k.focus_probe = s.focus_probe; k.focus_sat = s.focus_sat; k.opt = opt; k.cam = s.cam; k.epoch = s.epoch; k.fov_deg = s.fov_deg; k.ui_inset = s.ui_inset;
  k.hop_pending = s.hop_pending(); k.light_time = s.light_time; k.whatif = s.whatif(); k.whatif_id = s.whatif_id(); k.whatif_restarts = s.whatif_restarts;
  if (k.whatif) k.mass_scale = s.mass_scale;
  k.show_probes = s.show_probes; k.show_landmarks = s.show_landmarks; k.probe_data = probes::active();
  k.sat_data = satellites::active();
  if (k.sat_data) k.sat_tle_epoch = k.sat_data->tle_epoch(0);
  return k;
}

// does a cached overlay built for `a` stand for `b` (to within kOverlayTolPx)?
inline bool overlay_key_matches(const OverlayKey& a, const OverlayKey& b) {
  if (a.mode != b.mode || a.w != b.w || a.h != b.h || a.body != b.body || a.focus_probe != b.focus_probe || a.focus_sat != b.focus_sat ||
      !same_options(a.opt, b.opt) || a.fov_deg != b.fov_deg || a.ui_inset != b.ui_inset ||
      a.hop_pending != b.hop_pending || a.light_time != b.light_time || a.whatif != b.whatif || a.whatif_id != b.whatif_id || a.whatif_restarts != b.whatif_restarts ||
      a.mass_scale != b.mass_scale || a.show_probes != b.show_probes || a.show_landmarks != b.show_landmarks || a.probe_data != b.probe_data || a.sat_data != b.sat_data ||
      a.sat_tle_epoch.sec != b.sat_tle_epoch.sec || a.sat_tle_epoch.frac != b.sat_tle_epoch.frac)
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
