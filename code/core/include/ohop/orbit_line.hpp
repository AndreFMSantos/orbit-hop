#pragma once
// Orbit lines as screen-accurate polylines. The old overlay sampled 240 uniform points in eccentric anomaly E and dropped every segment with one
// end behind the camera: the chords missed the body by 2.0 body radii at Earth and 15.6 at Neptune, and a line running past the camera vanished.
// Here the ellipse is subdivided in E until the chord error on screen is below a fraction of a pixel (so the line is dense where it curves in the
// image: near the body, near the camera), the body's own E is always a vertex (the line passes through it exactly), and the line is clipped
// against a near plane in camera space (so what is in front is drawn all the way to the frame edge). Pure geometry, no Vulkan, no ImGui.
#include <algorithm>
#include <cmath>
#include <vector>

#include "camera.hpp"
#include "kepler.hpp"

namespace ohop::orbit_line {

struct LinePoint {
  Vec3 p;              // camera-relative, metres (ICRF axes)
  bool start = false;  // first point of a new polyline: do not join it to the previous point
};

constexpr size_t kMaxPoints = 4096;
constexpr double kNearPlane = 1.0;  // m in front of the camera

// Eccentric anomaly of a point of the ellipse: r is measured from the ellipse's focus (the centre body), in the same axes as shape.P and shape.Q
inline double anchor_anomaly(const kepler::OrbitShape& sh, Vec3 r) {
  const double b = sh.a * std::sqrt(1 - sh.e * sh.e);
  return std::atan2(dot(r, sh.Q) / b, dot(r, sh.P) / sh.a + sh.e);
}

namespace detail {

struct Ctx {
  const kepler::OrbitShape& sh;
  Vec3 centre, cam;
  const cam::Basis& b;
  double f;  // focal length, px
  int w, h;
  double occ_R = 0;  // radius of the sphere at the origin of the frame that hides what is behind it (0 = none)
  Vec3 at(double E) const { return centre + sh.point(E) - cam; }
  double depth(Vec3 p) const { return dot(p, b.fwd); }
  // screen position of a camera-relative point that is in front of the near plane
  void px(Vec3 p, double& x, double& y) const {
    const double z = depth(p);
    x = 0.5 * w + f * dot(p, b.right) / z;
    y = 0.5 * h - f * dot(p, b.up) / z;
  }
  // everything on the same side of the window, one window width or more away: the error there is invisible and unbounded
  bool far_out(double x, double y) const { return x < -w || x > 2 * w || y < -h || y > 2 * h; }
};

inline double dist_to_segment(double x, double y, double ax, double ay, double bx, double by) {
  const double dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy;
  const double t = l2 > 0 ? std::clamp(((x - ax) * dx + (y - ay) * dy) / l2, 0.0, 1.0) : 0.0;
  return std::hypot(x - (ax + t * dx), y - (ay + t * dy));
}

// does the chord between E0 and E1 (points A, B) need splitting? Tested at three interior points
inline bool needs_split(const Ctx& c, double E0, double E1, Vec3 A, Vec3 B, double tol_px, int depth_left) {
  if (depth_left <= 0) return false;
  const double za = c.depth(A), zb = c.depth(B);
  double ax = 0, ay = 0, bx = 0, by = 0;
  const bool fa = za > kNearPlane, fb = zb > kNearPlane;
  if (fa) c.px(A, ax, ay);
  if (fb) c.px(B, bx, by);
  for (const double t : {0.25, 0.5, 0.75}) {
    const Vec3 M = c.at(E0 + t * (E1 - E0));
    const bool fm = c.depth(M) > kNearPlane;
    if (fa && fb && fm) {
      double mx, my;
      c.px(M, mx, my);
      if (c.far_out(ax, ay) && c.far_out(bx, by) && c.far_out(mx, my)) continue;
      if (dist_to_segment(mx, my, ax, ay, bx, by) > tol_px) return true;
    } else if (fa || fb || fm) {
      // crosses the near plane: keep bisecting until the chord is short against its own offset from the view axis, so the direction in which
      // the line leaves the frame is right
      const double lat = std::hypot(dot(A, c.b.right), dot(A, c.b.up));
      if (norm(B - A) > 1e-4 * (lat + kNearPlane)) return true;
    }
  }
  // the limb of the occluding sphere: cut_behind_sphere decides on the CHORD, and near a tangent a chord that dips 0.05 px inside the limb hides a
  // stretch that is visible on the true curve (a 3 px error along the line). So chords that come within a few px of the limb, or straddle it, are
  // bisected until they are shorter than half a pixel.
  if (c.occ_R > 0 && fa && fb) {
    const double d = norm(c.cam), alpha = std::asin(std::min(1.0, c.occ_R / d)), margin = 3.0 / c.f;
    const Vec3 axis = (-1.0 / d) * c.cam;
    bool near = false, below = false, above = false;
    for (const double t : {0.0, 0.25, 0.5, 0.75, 1.0}) {
      const Vec3 p = A + t * (B - A);
      const double off = std::acos(std::clamp(dot(p, axis) / norm(p), -1.0, 1.0)) - alpha;
      near = near || std::abs(off) < margin;
      (off < 0 ? below : above) = true;
    }
    if ((near || (below && above)) && std::hypot(bx - ax, by - ay) > 0.5) return true;
  }
  return false;
}

}  // namespace detail

// The polyline of the ellipse `sh` (focus at `centre`) as seen from `cam_rel` (same frame as `centre`) with basis `b`: camera-relative points,
// every one in front of the near plane, at most kMaxPoints. `occluder_R` > 0: a sphere of that radius at the origin of the frame (the focus body)
// whose limb the chords are refined against, for cut_behind_sphere. `anchor_E` is the body's own anomaly: it is a vertex, and the polyline starts there.
inline std::vector<LinePoint> build(const kepler::OrbitShape& sh, Vec3 centre, double anchor_E, Vec3 cam_rel, const cam::Basis& b, double fov_y, int w, int h,
                                    double tol_px = 0.25, double occluder_R = 0) {
  std::vector<LinePoint> out;
  if (!sh.valid) return out;
  const detail::Ctx c{sh, centre, cam_rel, b, cam::focal_px(fov_y, h), w, h, norm(cam_rel) > occluder_R ? occluder_R : 0.0};
  constexpr double kTwoPi = 2 * M_PI;
  constexpr int kBase = 128;
  constexpr size_t kBudget = kMaxPoints - 256;  // the rest is for the points the near-plane clip adds

  // seed nodes: uniform, the body, and the point of the orbit nearest the camera (where a line running past it bends fastest)
  std::vector<double> E;
  for (int k = 0; k < kBase; ++k) E.push_back(anchor_E + kTwoPi * k / kBase);
  {
    double bestE = anchor_E, bestd = 1e300;
    for (int k = 0; k < 720; ++k) {
      const double e = anchor_E + kTwoPi * (k + 0.5) / 720, d = norm(c.at(e));
      if (d < bestd) { bestd = d; bestE = e; }
    }
    double lo = bestE - kTwoPi / 720, hi = bestE + kTwoPi / 720;  // golden-section: the distance is unimodal this close to its minimum
    for (int it = 0; it < 60; ++it) {
      const double m1 = lo + 0.382 * (hi - lo), m2 = lo + 0.618 * (hi - lo);
      if (norm(c.at(m1)) < norm(c.at(m2))) hi = m2; else lo = m1;
    }
    E.push_back(0.5 * (lo + hi));
  }
  E.push_back(anchor_E + kTwoPi);
  std::sort(E.begin(), E.end());
  E.erase(std::unique(E.begin(), E.end(), [](double a, double b2) { return b2 - a < 1e-12; }), E.end());

  // refine breadth-first so the budget is spent evenly: each pass splits every interval that still needs it
  struct Iv { double e0, e1; Vec3 a, b; bool done; };
  std::vector<Iv> iv;
  for (size_t i = 0; i + 1 < E.size(); ++i) iv.push_back({E[i], E[i + 1], c.at(E[i]), c.at(E[i + 1]), false});
  for (int pass = 0; pass < 48; ++pass) {
    std::vector<Iv> next;
    next.reserve(iv.size() * 2);
    bool any = false;
    for (size_t i = 0; i < iv.size(); ++i) {
      const Iv& v = iv[i];
      if (!v.done && next.size() + (iv.size() - i) < kBudget &&
          detail::needs_split(c, v.e0, v.e1, v.a, v.b, tol_px, 48 - pass)) {
        const double em = 0.5 * (v.e0 + v.e1);
        const Vec3 m = c.at(em);
        next.push_back({v.e0, em, v.a, m, false});
        next.push_back({em, v.e1, m, v.b, false});
        any = true;
      } else {
        Iv d = v;
        d.done = true;
        next.push_back(d);
      }
    }
    iv.swap(next);
    if (!any) break;
  }

  // clip against the near plane: a segment with one end behind the camera is cut where it crosses, not dropped
  bool open = false;  // the last emitted point ends the current polyline
  auto emit = [&](Vec3 p, bool start) { out.push_back({p, start}); };
  for (const Iv& v : iv) {
    const double za = c.depth(v.a) - kNearPlane, zb = c.depth(v.b) - kNearPlane;
    if (za > 0 && zb > 0) {
      if (!open) emit(v.a, true);
      emit(v.b, false);
      open = true;
    } else if (za > 0) {  // leaves the front half-space
      if (!open) emit(v.a, true);
      emit(v.a + (za / (za - zb)) * (v.b - v.a), false);
      open = false;
    } else if (zb > 0) {  // enters it
      emit(v.a + (za / (za - zb)) * (v.b - v.a), true);
      emit(v.b, false);
      open = true;
    } else {
      open = false;
    }
  }
  if (out.size() > kMaxPoints) out.resize(kMaxPoints);
  return out;
}

// Removes the parts of the polyline hidden behind a sphere of radius R whose centre is at the origin; `cam_rel` is the camera's position in that
// frame (the points of `pts` are camera-relative). A point is hidden when the ray from the camera to it meets the sphere first. The hidden part of a
// straight segment is one interval around the point that looks most directly at the sphere's centre (the angle to a fixed direction is unimodal
// along a line), so that point is found by golden section and the two edges by bisection: the cut is on the limb, not at a segment end.
inline std::vector<LinePoint> cut_behind_sphere(const std::vector<LinePoint>& pts, Vec3 cam_rel, double R) {
  if (norm(cam_rel) <= R) return pts;  // the camera is inside the body (or at its centre): nothing is behind it, and the axis below would be undefined
  auto hidden = [&](Vec3 p) {
    const double dn = norm(p);
    if (dn == 0) return false;
    const cam::Hit hit = cam::ray_sphere(cam_rel, (1.0 / dn) * p, R);
    return hit.hit && hit.t < dn;
  };
  const Vec3 axis = normalize(-1.0 * cam_rel);  // from the camera to the sphere's centre (camera-relative frame: the centre is at -cam_rel)
  auto angle_off = [&](Vec3 p) { return norm(cross(normalize(p), axis)) + (dot(p, axis) > 0 ? 0.0 : 10.0); };
  std::vector<LinePoint> out;
  bool open = false;
  auto emit = [&](Vec3 p, bool start) { out.push_back({p, start}); };
  for (size_t i = 0; i < pts.size(); ++i) {
    if (pts[i].start || i == 0) {
      open = false;
      if (i + 1 == pts.size() || pts[i].start) {
        if (hidden(pts[i].p)) continue;
        emit(pts[i].p, true);
        open = true;
        continue;
      }
    }
    const Vec3 a = pts[i - 1].p, b = pts[i].p;
    const bool ha = hidden(a), hb = hidden(b);
    double lo = 0, hi = 1;  // hidden interval [t0, t1] of the segment, if any
    double w = -1;          // a parameter known to be hidden
    if (ha) w = 0; else if (hb) w = 1;
    else {
      double l = 0, h = 1;
      for (int it = 0; it < 60; ++it) {
        const double m1 = l + 0.382 * (h - l), m2 = l + 0.618 * (h - l);
        if (angle_off(a + m1 * (b - a)) < angle_off(a + m2 * (b - a))) h = m2; else l = m1;
      }
      const double t = 0.5 * (l + h);
      if (hidden(a + t * (b - a))) w = t;
    }
    if (w < 0) {  // wholly in view
      if (!open) emit(a, true);
      emit(b, false);
      open = true;
      continue;
    }
    lo = ha ? 0 : [&] { double v = 0, hd = w; for (int it = 0; it < 50; ++it) { const double m = 0.5 * (v + hd); if (hidden(a + m * (b - a))) hd = m; else v = m; } return v; }();
    hi = hb ? 1 : [&] { double hd = w, v = 1; for (int it = 0; it < 50; ++it) { const double m = 0.5 * (hd + v); if (hidden(a + m * (b - a))) hd = m; else v = m; } return v; }();
    if (!ha) {  // the part before the sphere
      if (!open) emit(a, true);
      emit(a + lo * (b - a), false);
    }
    open = false;
    if (!hb) {  // the part after it
      emit(a + hi * (b - a), true);
      emit(b, false);
      open = true;
    }
  }
  return out;
}

}  // namespace ohop::orbit_line
