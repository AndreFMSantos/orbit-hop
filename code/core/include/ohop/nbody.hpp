#pragma once
// "What if" mode: a gravitational N-body integration of the whole catalogue (point masses, Newtonian gravity, no relativity, no asteroids, no
// oblateness), started from the JPL state at a chosen instant. 4th-order symplectic (Yoshida) composition of the leapfrog: bounded energy error,
// exactly time-reversible up to rounding. Used to ask "what if Jupiter were 100 times heavier?" and to measure how far plain Newtonian gravity
// drifts from DE441 (reported, not hidden).
#include <algorithm>
#include <cmath>
#include <deque>
#include <utility>
#include <vector>

#include "bodies.hpp"
#include "kepler.hpp"
#include "orientation.hpp"

namespace ohop::nbody {

struct State { std::vector<Vec3> r, v; };

// A body that fell into another (v3): with point masses it would pass through the planet's centre at hundreds of km/s, a pass no fixed step resolves, and
// be flung out of the solar system. Instead it merges with what it hit (mass and momentum conserved) and leaves the run.
struct Merge { int body = -1, into = -1; time::Epoch t; };

// Oblateness of a planet (J2, equatorial radius, spin axis in ICRF) acting on its moons: it dominates the motion of Io, Ganymede, Titan, ... which
// a point-mass model gets wrong by an orbit per year. The axis is fixed at its J2000 direction (precession is slower than the effect matters).
struct Oblate { int body = -1; double j2 = 0, radius = 0; Vec3 axis{0, 0, 1}; };

inline std::vector<Oblate> default_oblateness() {
  struct D { const char* name; double j2, req_km; };
  const D d[] = {{"earth", 1.08263e-3, 6378.137}, {"mars", 1.96045e-3, 3396.19}, {"jupiter", 1.4736e-2, 71492.0}, {"saturn", 1.6298e-2, 60268.0},
                 {"uranus", 3.34343e-3, 25559.0}, {"neptune", 3.411e-3, 24764.0}};
  std::vector<Oblate> out;
  const time::Epoch j2000{0, 0.0};
  for (const D& x : d) {
    Oblate o;
    o.body = bodies::find(x.name);
    o.j2 = x.j2; o.radius = x.req_km * 1e3;
    const int oi = orient::find(x.name);
    if (oi >= 0) { const orient::Mat3 m = orient::body_to_icrf(oi, j2000); o.axis = Vec3{m.r0.z, m.r1.z, m.r2.z}; }
    out.push_back(o);
  }
  return out;
}

class System {
 public:
  // masses as GM (m^3/s^2) per catalogue body; initial barycentric states from `init`
  System(std::vector<double> gm, State init, const time::Epoch& t0, std::vector<Oblate> oblate = {}) : gm_(std::move(gm)), s_(std::move(init)), t_(t0), oblate_(std::move(oblate)) {
    active_.assign(gm_.size(), 1);
    refresh_lists_();
  }

  static System from_catalogue(const time::Epoch& t, const std::vector<double>& mass_scale = {}) {
    const auto& cat = bodies::catalogue();
    std::vector<double> gm(cat.size());
    State s;
    for (size_t i = 0; i < cat.size(); ++i) {
      gm[i] = cat[i].gm * (i < mass_scale.size() ? mass_scale[i] : 1.0);
      const kepler::State k = bodies::state(int(i), t);
      s.r.push_back(k.r); s.v.push_back(k.v);
    }
    System sys(std::move(gm), std::move(s), t, default_oblateness());
    // a moon with no position at t (the v3 small moons without moons.obe) would sit at its planet's centre: it takes no part, it only drifts
    for (size_t i = 0; i < cat.size(); ++i) sys.active_[i] = bodies::exists(int(i), t) ? 1 : 0;
    sys.radius_.assign(cat.size(), 0.0);
    for (size_t i = 0; i < cat.size(); ++i) sys.radius_[i] = bodies::bounding_radius(int(i));
    sys.refresh_lists_();
    sys.apply_glue_();  // an absent moon starts on its planet (bodies::state gave it the planet's mean-element place, not the ephemeris one)
    return sys;
  }
  bool active(size_t i) const { return active_[i] != 0; }

  const time::Epoch& time() const { return t_; }
  const State& state() const { return s_; }
  const std::vector<double>& gm() const { return gm_; }

  // Pairwise point-mass gravity over the interacting pairs (pairs_), then the J2 term of each oblate planet on its own moons (j2_pairs_). Both lists
  // are built once (refresh_lists_): with 31 bodies at 1 month/s this runs ~4400 times per 60 Hz frame, and the square root and division of each pair
  // are nearly all of the cost.
  void accel(const std::vector<Vec3>& r, std::vector<Vec3>& a) const {
    a.assign(r.size(), Vec3{0, 0, 0});
    for (const auto& [ii, jj] : pairs_) {
      const size_t i = size_t(ii), j = size_t(jj);
      const double dx = r[j].x - r[i].x, dy = r[j].y - r[i].y, dz = r[j].z - r[i].z;
      const double d2 = dx * dx + dy * dy + dz * dz, inv = 1.0 / (d2 * std::sqrt(d2));
      const double fi = gm_[j] * inv, fj = gm_[i] * inv;
      a[i].x += fi * dx; a[i].y += fi * dy; a[i].z += fi * dz;
      a[j].x -= fj * dx; a[j].y -= fj * dy; a[j].z -= fj * dz;
    }
    for (const auto& [mo, k] : j2_pairs_) {  // only the planet's own moons feel the quadrupole
      const Oblate& o = oblate_[size_t(k)];
      const size_t pl = size_t(o.body), mm = size_t(mo);
      const Vec3 d = r[mm] - r[pl];
      const double rr = norm(d), s = dot(d, o.axis) / rr;
      const Vec3 uhat = (1.0 / rr) * d;
      const double kk = -1.5 * o.j2 * gm_[pl] * o.radius * o.radius / (rr * rr * rr * rr);
      const Vec3 f = kk * ((1.0 - 5.0 * s * s) * uhat + (2.0 * s) * o.axis);
      a[mm] = a[mm] + f;
      a[pl] = a[pl] - (gm_[mm] / gm_[pl]) * f;
    }
  }

  // one Yoshida-4 step (dt may be negative)
  void step(double dt) {
    static const double cr = std::cbrt(2.0), w1 = 1.0 / (2.0 - cr), w0 = -cr * w1;
    const double c[4] = {0.5 * w1, 0.5 * (w0 + w1), 0.5 * (w0 + w1), 0.5 * w1}, d[3] = {w1, w0, w1};
    for (int k = 0; k < 3; ++k) {
      drift(c[k] * dt);
      accel(s_.r, a_);
      for (size_t i = 0; i < s_.v.size(); ++i) s_.v[i] = s_.v[i] + (d[k] * dt) * a_[i];
    }
    drift(c[3] * dt);
    t_ = time::advance(t_, dt);
  }

  // integrate to `target` with steps of at most max_dt
  void advance_to(const time::Epoch& target, double max_dt = 30.0) {
    double rem = time::diff(target, t_);
    if (rem == 0) return;
    const int n = std::max(1, int(std::ceil(std::abs(rem) / max_dt)));
    const double dt = rem / n;
    for (int i = 0; i < n; ++i) { step(dt); if (!contacts_.empty()) contacts(); }
  }
  const std::vector<Merge>& merges() const { return merges_; }

  double energy() const {
    double e = 0;
    const size_t n = gm_.size();
    for (size_t i = 0; i < n; ++i) if (active_[i]) e += 0.5 * gm_[i] * dot(s_.v[i], s_.v[i]);
    for (const auto& [i, j] : pairs_) e -= gm_[size_t(i)] * gm_[size_t(j)] / norm(s_.r[size_t(i)] - s_.r[size_t(j)]);
    const auto& cat = bodies::catalogue();
    for (const Oblate& o : oblate_) {
      if (o.body < 0 || size_t(o.body) >= n) continue;
      for (size_t m = 0; m < n; ++m) {
        if (cat[m].parent != o.body || !active_[m]) continue;
        const Vec3 d = s_.r[m] - s_.r[size_t(o.body)];
        const double rr = norm(d), s = dot(d, o.axis) / rr;
        e += gm_[m] * gm_[size_t(o.body)] * o.j2 * o.radius * o.radius * 0.5 * (3 * s * s - 1) / (rr * rr * rr);  // J2 potential energy
      }
    }
    return e;  // in units of (m^3/s^2) x (m^2/s^2) / (m^3/s^2): "GM-weighted"; only relative changes matter
  }
  Vec3 angular_momentum() const {
    Vec3 L{0, 0, 0};
    for (size_t i = 0; i < gm_.size(); ++i) if (active_[i]) L = L + gm_[i] * cross(s_.r[i], s_.v[i]);
    return L;
  }

 private:
  void drift(double h) {
    for (size_t i = 0; i < s_.r.size(); ++i) s_.r[i] = s_.r[i] + h * s_.v[i];
    apply_glue_();
  }
  void apply_glue_() { for (const auto& [b, host] : glue_) { s_.r[size_t(b)] = s_.r[size_t(host)]; s_.v[size_t(b)] = s_.v[size_t(host)]; } }
  // after a step: a body inside one of its ancestors (closer than the two radii) merges into it, momentum and centre of mass conserved
  void contacts() {
    bool changed = false;
    for (const auto& [b, a] : contacts_) {
      const size_t i = size_t(b), j = size_t(a);
      if (!active_[i] || !active_[j]) continue;
      const Vec3 d = s_.r[i] - s_.r[j];
      const double lim = radius_[i] + radius_[j];
      if (dot(d, d) >= lim * lim) continue;
      const double g = gm_[i] + gm_[j];
      s_.r[j] = (1.0 / g) * (gm_[i] * s_.r[i] + gm_[j] * s_.r[j]);
      s_.v[j] = (1.0 / g) * (gm_[i] * s_.v[i] + gm_[j] * s_.v[j]);
      gm_[j] = g;
      active_[i] = 0;
      s_.r[i] = s_.r[j]; s_.v[i] = s_.v[j];
      merges_.push_back({b, a, t_});
      changed = true;
    }
    if (changed) refresh_lists_();
  }
  std::vector<double> gm_;
  State s_;
  time::Epoch t_;
  std::vector<Oblate> oblate_;
  std::vector<Vec3> a_;
  std::vector<char> active_;
  std::vector<double> radius_;                    // per body, for contacts (empty: no contact test, as for hand-made systems)
  std::vector<std::pair<int, int>> contacts_;     // (body, one of its ancestors), both taking part: a moon and its planet or the Sun, a planet and the Sun
  std::vector<std::pair<int, int>> glue_;         // (body that does not take part, the body it rides on): kept on it, so it never drifts off unseen
  std::vector<Merge> merges_;
  std::vector<std::pair<int, int>> pairs_;        // (i, j), i < j: the pairs of bodies that take part and attract each other
  std::vector<std::pair<int, int>> j2_pairs_;     // (moon, index in oblate_) for every live moon of a live oblate planet
  // v3: the moons of two different planets do not attract each other. The largest such pull is Ganymede's on the Moon, ~2e-11 m/s^2, and what it changes
  // relative to the Earth is a thousand times less: nothing the app can show, while those pairs were 172 of the 465 (37 % of the cost). Leaving whole
  // pair terms out keeps an exact Hamiltonian (energy() leaves them out too), so the run still conserves energy, momentum and angular momentum.
  void refresh_lists_() {
    pairs_.clear(); j2_pairs_.clear(); contacts_.clear(); glue_.clear();
    const auto& cat = bodies::catalogue();
    for (size_t i = 0; i < gm_.size() && i < cat.size(); ++i) {
      if (!active_[i]) {
        int host = cat[i].parent;
        for (const Merge& m : merges_) if (m.body == int(i)) host = m.into;
        while (host >= 0 && !active_[size_t(host)]) {  // what it rode on may itself have fallen in: follow it down
          int next = cat[size_t(host)].parent;
          for (const Merge& m : merges_) if (m.body == host) next = m.into;
          host = next;
        }
        if (host >= 0) glue_.push_back({int(i), host});
        continue;
      }
      if (radius_.empty()) continue;
      for (int a = cat[i].parent; a >= 0; a = cat[size_t(a)].parent)
        if (active_[size_t(a)]) contacts_.push_back({int(i), a});
    }
    auto host = [&](size_t i) { return i < cat.size() && cat[i].parent > 0 ? cat[i].parent : -1; };  // the planet of a moon, -1 for the Sun and planets
    for (size_t i = 0; i < gm_.size(); ++i)
      for (size_t j = i + 1; j < gm_.size(); ++j) {
        if (!active_[i] || !active_[j]) continue;
        if (host(i) > 0 && host(j) > 0 && host(i) != host(j)) continue;
        pairs_.push_back({int(i), int(j)});
      }
    for (size_t k = 0; k < oblate_.size(); ++k) {
      const Oblate& o = oblate_[k];
      if (o.body < 0 || size_t(o.body) >= gm_.size() || !active_[size_t(o.body)]) continue;
      for (size_t mo = 0; mo < gm_.size() && mo < cat.size(); ++mo)
        if (cat[mo].parent == o.body && active_[mo]) j2_pairs_.push_back({int(mo), int(k)});
    }
  }
};

// A run that follows a clock and keeps a short history, so the light-time solver can ask for positions a few hours in the past (cubic Hermite
// between the stored states, which carry velocities).
class Run {
 public:
  explicit Run(System sys, double history_s = 8 * 3600.0, double cadence_s = 60.0) : sys_(std::move(sys)), history_s_(history_s), cadence_(cadence_s) { push(); }

  void advance_to(const time::Epoch& target) {
    if (time::diff(target, sys_.time()) < 0) return;  // forward only
    while (time::diff(target, sys_.time()) > 1e-9) {
      const double h = std::min(time::diff(target, sys_.time()), cadence_);
      sys_.advance_to(time::advance(sys_.time(), h), 30.0);
      push();
    }
  }
  const time::Epoch& time() const { return sys_.time(); }
  const System& system() const { return sys_; }
  size_t history_size() const { return hist_.size(); }  // bounded whatever the run length: history_s / cadence + 2, plus one short step per advance_to() inside the window
  double history_s() const { return history_s_; }
  // How many times a full history was asked for a time older than it holds (the answer was the oldest state): the caller says so instead of drawing it silently
  long clamped_queries() const { return clamped_; }

  // state of body i at time t (within the history, else clamped to its ends)
  bool state(int i, const time::Epoch& t, kepler::State& out) const {
    if (hist_.empty()) return false;
    const double x = time::diff(t, hist_.front().t);
    const double span = time::diff(hist_.back().t, hist_.front().t);
    if (span <= 0 || x <= 0) {
      if (span > 0 && span >= history_s_ - 2 * cadence_) ++clamped_;  // not a start-up (the history still filling), a real overrun
      out = {hist_.front().s.r[size_t(i)], hist_.front().s.v[size_t(i)]};
      return true;
    }
    if (x >= span) { out = {hist_.back().s.r[size_t(i)], hist_.back().s.v[size_t(i)]}; return true; }
    const size_t k = std::min(hist_.size() - 2, size_t(std::upper_bound(hist_.begin(), hist_.end(), x, [&](double v, const Entry& e) { return v < time::diff(e.t, hist_.front().t); }) - hist_.begin()) - 1);
    const Entry &a = hist_[k], &b = hist_[k + 1];
    const double h = time::diff(b.t, a.t), u = (x - time::diff(a.t, hist_.front().t)) / h;
    const double u2 = u * u, u3 = u2 * u, h00 = 2 * u3 - 3 * u2 + 1, h10 = u3 - 2 * u2 + u, h01 = -2 * u3 + 3 * u2, h11 = u3 - u2;
    const Vec3 &ra = a.s.r[size_t(i)], &rb = b.s.r[size_t(i)], &va = a.s.v[size_t(i)], &vb = b.s.v[size_t(i)];
    out.r = h00 * ra + (h10 * h) * va + h01 * rb + (h11 * h) * vb;
    out.v = (1.0 / h) * ((6 * u2 - 6 * u) * ra + (3 * u2 - 4 * u + 1) * h * va + (-6 * u2 + 6 * u) * rb + (3 * u2 - 2 * u) * h * vb);
    return true;
  }

 private:
  struct Entry { time::Epoch t; State s; };
  void push() {
    hist_.push_back({sys_.time(), sys_.state()});
    while (hist_.size() > 2 && time::diff(hist_.back().t, hist_.front().t) > history_s_) hist_.pop_front();
  }
  System sys_;
  double history_s_, cadence_;
  mutable long clamped_ = 0;
  std::deque<Entry> hist_;
};

}  // namespace ohop::nbody
