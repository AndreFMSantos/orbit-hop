#pragma once
// Independent oracle for the atmosphere: a Monte Carlo path tracer in the spherical shell, every scattering order, Rayleigh + Cornette-Shanks phase
// functions sampled exactly (rejection), a Lambert ground, next-event estimation towards the Sun, forced first collision. One wavelength (channel)
// at a time. It shares nothing with the renderer's model but the medium itself (atmosphere::Params): no LUTs, no isotropic-phase approximation.
// Units as in atmosphere::integrate: the in-scattered radiance for irradiance E = 1 (a white Lambert surface facing the Sun has radiance 1).
// Only light whose last event before the camera is a scattering in the air is counted (what the renderer adds as in-scatter); the surface seen
// directly is the renderer's surface term and is not counted.
#include <cmath>
#include <random>
#include <thread>

#include "ohop/atmosphere.hpp"

namespace ohop::atmosphere::mc {

struct Medium1 {  // one channel
  double bR, bM, bA, bO, HR, HM;
  double ext(double h) const { return bR * std::exp(-h / HR) + (bM + bA) * std::exp(-h / HM) + bO * ozone_density(h); }
  double scR(double h) const { return bR * std::exp(-h / HR); }
  double scM(double h) const { return bM * std::exp(-h / HM); }
};

inline Medium1 channel(const Params& p, int c) {
  auto pick = [c](Vec3 v) { return c == 0 ? v.x : c == 1 ? v.y : v.z; };
  return {pick(p.beta_rayleigh), pick(p.beta_mie), pick(p.beta_abs), pick(p.beta_ozone), p.H_rayleigh, p.H_mie};
}

struct Tracer {
  const Params& p;
  Medium1 m;
  double R, Rt, A;
  Vec3 sun;
  static constexpr int kSteps = 160;

  // the part of the ray inside the shell: [t0, t1]; ground = it ends on the planet
  bool segment(Vec3 x, Vec3 w, double& t0, double& t1, bool& ground) const {
    const double b = dot(x, w), c = dot(x, x) - Rt * Rt, disc = b * b - c;
    if (disc <= 0) return false;
    const double sq = std::sqrt(disc);
    t0 = std::max(-b - sq, 0.0);
    t1 = -b + sq;
    if (t1 <= 0) return false;
    ground = false;
    const double dg = b * b - (dot(x, x) - R * R);
    if (dg > 0) {
      const double tg = -b - std::sqrt(dg);
      if (tg > 1e-6) { t1 = tg; ground = true; }
    }
    return t1 > t0;
  }
  double height(Vec3 y) const { return norm(y) - R; }
  double depth(Vec3 x, Vec3 w, double t0, double t1) const {
    const double dt = (t1 - t0) / kSteps;
    double tau = 0;
    for (int k = 0; k < kSteps; ++k) tau += m.ext(height(x + (t0 + (k + 0.5) * dt) * w)) * dt;
    return tau;
  }
  double sun_trans(Vec3 y) const {
    double t0, t1;
    bool ground;
    if (!segment(y, sun, t0, t1, ground)) return 1.0;
    if (ground) return 0.0;
    return std::exp(-depth(y, sun, t0, t1));
  }
  // distance along w (from x) at which the optical depth reaches `target`; false if the segment ends first
  bool advance(Vec3 x, Vec3 w, double t0, double t1, double target, double& t) const {
    const double dt = (t1 - t0) / kSteps;
    double tau = 0;
    for (int k = 0; k < kSteps; ++k) {
      const double s = m.ext(height(x + (t0 + (k + 0.5) * dt) * w));
      if (tau + s * dt >= target) { t = t0 + k * dt + (target - tau) / s; return true; }
      tau += s * dt;
    }
    return false;
  }
  static Vec3 around(Vec3 w, double cos_t, double phi) {  // the direction at angle acos(cos_t) from w, azimuth phi
    const Vec3 a = std::abs(w.x) < 0.9 ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
    const Vec3 u = normalize(cross(w, a)), v = cross(w, u);
    const double s = std::sqrt(std::max(0.0, 1 - cos_t * cos_t));
    return (s * std::cos(phi)) * u + (s * std::sin(phi)) * v + cos_t * w;
  }

  // one path; returns its contribution
  template <class Rng>
  double path(Vec3 cam, Vec3 d, Rng& rng) const {
    std::uniform_real_distribution<double> U(0.0, 1.0);
    Vec3 x = cam, w = d;
    double beta = 1.0;
    double L = 0;
    bool first = true;
    for (int bounce = 0; bounce < 2000; ++bounce) {
      double t0, t1;
      bool ground;
      if (!segment(x, w, t0, t1, ground)) break;
      double t;
      if (first) {  // forced first collision: an event in the air, weighted by its probability
        const double tau = depth(x, w, t0, t1);
        const double pc = 1 - std::exp(-tau);
        if (pc <= 0) break;
        beta *= pc;
        if (!advance(x, w, t0, t1, -std::log(1 - U(rng) * pc), t)) t = t1;  // round-off at the far end
        first = false;
      } else if (!advance(x, w, t0, t1, -std::log(1 - U(rng)), t)) {
        if (!ground) break;  // out to space
        // Lambert ground
        const Vec3 g = x + t1 * w, n = normalize(g);
        const double cs = dot(n, sun);
        if (cs > 0) L += beta * A * cs * sun_trans(g + 1e-3 * n);
        beta *= A;
        x = g + 1e-3 * n;
        w = around(n, std::sqrt(U(rng)), 2 * M_PI * U(rng));  // cosine-weighted
        if (beta < 0.1) { if (U(rng) * 0.1 > beta) break; beta = 0.1; }
        continue;
      }
      const Vec3 y = x + t * w;
      const double h = height(y), sr = m.scR(h), sm = m.scM(h), ss = sr + sm;
      beta *= ss / m.ext(h);  // single-scattering albedo
      const double cs = dot(w, sun);
      L += beta * (sr * rayleigh_phase(cs) + sm * mie_phase(cs, p.g)) / ss * M_PI * sun_trans(y);  // irradiance pi x E, E = 1
      // new direction: Rayleigh or Mie by their share, each sampled exactly
      double ct;
      if (U(rng) * ss < sr) {
        do { ct = 2 * U(rng) - 1; } while (U(rng) * 2 > 1 + ct * ct);
      } else {
        const double g = p.g;
        do {
          if (std::abs(g) < 1e-6) {
            ct = 2 * U(rng) - 1;  // the inversion below divides by g
          } else {
            const double q = (1 - g * g) / (1 - g + 2 * g * U(rng));
            ct = (1 + g * g - q * q) / (2 * g);
          }
        } while (U(rng) * 2 > 1 + ct * ct);  // Cornette-Shanks = Henyey-Greenstein x 3/2 (1 + c^2) / (2 + g^2)
      }
      w = around(w, std::clamp(ct, -1.0, 1.0), 2 * M_PI * U(rng));
      x = y;
      if (beta < 0.1) { if (U(rng) * 0.1 > beta) break; beta = 0.1; }
    }
    return L;
  }
};

struct Estimate { Vec3 mean, sigma; };  // per channel: mean and its standard error

// in-scattered radiance along the ray cam + t d (E = 1), `paths` paths per channel, the three channels on three threads; deterministic for a seed
inline Estimate radiance(const Params& p, double R, Vec3 cam, Vec3 d, Vec3 sun, int paths, uint64_t seed = 1) {
  double mean[3], sig[3];
  auto run = [&](int c) {
    const Tracer tr{p, channel(p, c), R, R + p.top, c == 0 ? p.ground_albedo.x : c == 1 ? p.ground_albedo.y : p.ground_albedo.z, sun};
    std::mt19937_64 rng(seed * 7919 + uint64_t(c));
    double s = 0, s2 = 0;
    for (int i = 0; i < paths; ++i) { const double v = tr.path(cam, d, rng); s += v; s2 += v * v; }
    mean[c] = s / paths;
    sig[c] = std::sqrt(std::max(0.0, s2 / paths - mean[c] * mean[c]) / paths);
  };
  std::thread t1(run, 1), t2(run, 2);
  run(0);
  t1.join(); t2.join();
  return {{mean[0], mean[1], mean[2]}, {sig[0], sig[1], sig[2]}};
}

}  // namespace ohop::atmosphere::mc
