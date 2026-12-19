#pragma once
// "What if" mode: a gravitational N-body integration of the whole catalogue (point masses, Newtonian gravity, no relativity, no asteroids, no
// oblateness), started from the JPL state at a chosen instant. 4th-order symplectic (Yoshida) composition of the leapfrog: bounded energy error,
// exactly time-reversible up to rounding. Used to ask "what if Jupiter were 100 times heavier?" and to measure how far plain Newtonian gravity
// drifts from DE441 (reported, not hidden).
#include <algorithm>
#include <cmath>
#include <deque>
#include <vector>

#include "bodies.hpp"
#include "kepler.hpp"
#include "orientation.hpp"

namespace ohop::nbody {

struct State { std::vector<Vec3> r, v; };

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
  System(std::vector<double> gm, State init, const time::Epoch& t0, std::vector<Oblate> oblate = {}) : gm_(std::move(gm)), s_(std::move(init)), t_(t0), oblate_(std::move(oblate)) {}

  static System from_catalogue(const time::Epoch& t, const std::vector<double>& mass_scale = {}) {
    const auto& cat = bodies::catalogue();
    std::vector<double> gm(cat.size());
    State s;
    for (size_t i = 0; i < cat.size(); ++i) {
      gm[i] = cat[i].gm * (i < mass_scale.size() ? mass_scale[i] : 1.0);
      const kepler::State k = bodies::state(int(i), t);
      s.r.push_back(k.r); s.v.push_back(k.v);
    }
    return System(std::move(gm), std::move(s), t, default_oblateness());
  }

  const time::Epoch& time() const { return t_; }
  const State& state() const { return s_; }
  const std::vector<double>& gm() const { return gm_; }

  void accel(const std::vector<Vec3>& r, std::vector<Vec3>& a) const {
    const size_t n = r.size();
    a.assign(n, Vec3{0, 0, 0});
    for (size_t i = 0; i < n; ++i)
      for (size_t j = i + 1; j < n; ++j) {
        const Vec3 d = r[j] - r[i];
        const double d2 = dot(d, d), inv = 1.0 / (d2 * std::sqrt(d2));
        a[i] = a[i] + (gm_[j] * inv) * d;
        a[j] = a[j] - (gm_[i] * inv) * d;
      }
    const auto& cat = bodies::catalogue();
    for (const Oblate& o : oblate_) {
      if (o.body < 0 || size_t(o.body) >= n) continue;
      for (size_t m = 0; m < n; ++m) {
        if (cat[m].parent != o.body) continue;                      // only the planet's own moons feel the quadrupole
        const Vec3 d = r[m] - r[size_t(o.body)];
        const double rr = norm(d), s = dot(d, o.axis) / rr;
        const Vec3 uhat = (1.0 / rr) * d;
        const double k = -1.5 * o.j2 * gm_[size_t(o.body)] * o.radius * o.radius / (rr * rr * rr * rr);
        const Vec3 f = k * ((1.0 - 5.0 * s * s) * uhat + (2.0 * s) * o.axis);
        a[m] = a[m] + f;
        a[size_t(o.body)] = a[size_t(o.body)] - (gm_[m] / gm_[size_t(o.body)]) * f;
      }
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
    for (int i = 0; i < n; ++i) step(dt);
  }

  double energy() const {
    double e = 0;
    const size_t n = gm_.size();
    for (size_t i = 0; i < n; ++i) {
      e += 0.5 * gm_[i] * dot(s_.v[i], s_.v[i]);
      for (size_t j = i + 1; j < n; ++j) e -= gm_[i] * gm_[j] / norm(s_.r[i] - s_.r[j]);
    }
    const auto& cat = bodies::catalogue();
    for (const Oblate& o : oblate_) {
      if (o.body < 0 || size_t(o.body) >= n) continue;
      for (size_t m = 0; m < n; ++m) {
        if (cat[m].parent != o.body) continue;
        const Vec3 d = s_.r[m] - s_.r[size_t(o.body)];
        const double rr = norm(d), s = dot(d, o.axis) / rr;
        e += gm_[m] * gm_[size_t(o.body)] * o.j2 * o.radius * o.radius * 0.5 * (3 * s * s - 1) / (rr * rr * rr);  // J2 potential energy
      }
    }
    return e;  // in units of (m^3/s^2) x (m^2/s^2) / (m^3/s^2): "GM-weighted"; only relative changes matter
  }
  Vec3 angular_momentum() const {
    Vec3 L{0, 0, 0};
    for (size_t i = 0; i < gm_.size(); ++i) L = L + gm_[i] * cross(s_.r[i], s_.v[i]);
    return L;
  }

 private:
  void drift(double h) { for (size_t i = 0; i < s_.r.size(); ++i) s_.r[i] = s_.r[i] + h * s_.v[i]; }
  std::vector<double> gm_;
  State s_;
  time::Epoch t_;
  std::vector<Oblate> oblate_;
  std::vector<Vec3> a_;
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
