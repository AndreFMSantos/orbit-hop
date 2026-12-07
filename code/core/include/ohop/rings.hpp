#pragma once
// Planetary rings: radial optical depth profiles from the published ring boundaries, and a bounded radiance model for a thin slab.
// Sources (radii in km from the planet centre): Saturn D/C/B/A/F ring and gap boundaries (Cassini; JPL/NASA Saturn ring fact sheets), Uranus ring radii
// (Voyager/occultations), Neptune Galle/Le Verrier/Arago/Adams. Optical depths are representative values, not a fit: the geometry is exact, the
// texture of the rings is procedural (a radial ripple), and Saturn's brightness is a Lambert-limited slab.
#include <algorithm>
#include <cmath>

namespace ohop::rings {

enum Id { kSaturn = 0, kUranus = 1, kNeptune = 2 };

struct System { double inner_km, outer_km, omega; };  // plane-hit range, single-scattering albedo

constexpr System kSystems[3] = {{66900.0, 140400.0, 0.6}, {41700.0, 51400.0, 0.06}, {41800.0, 63100.0, 0.06}};

inline double box(double r, double lo, double hi) { return r >= lo && r < hi ? 1.0 : 0.0; }

// optical depth at radius r_km
inline double tau(int id, double r) {
  if (id == kSaturn) {
    double t = 0;
    t += 0.02 * box(r, 66900, 74510);                                    // D
    t += 0.12 * box(r, 74510, 91975);                                    // C
    t += 1.50 * box(r, 91975, 117507);                                   // B
    t += 0.10 * box(r, 117507, 122053);                                  // Cassini division
    t += (0.60 - 0.58 * box(r, 133423, 133745)) * box(r, 122053, 136774);  // A ring with the Encke gap
    t += 0.30 * box(r, 140080, 140280);                                  // F ring
    const double ripple = 1.0 + 0.2 * std::sin(r / 80.0) * std::sin(r / 310.0);  // fine ringlet structure (procedural)
    return t * (t > 0.2 ? ripple : 1.0);
  }
  if (id == kUranus) {
    struct R { double c, w, t; };
    static const R rs[] = {{41837, 2, 0.3}, {42235, 2, 0.3}, {42571, 2.5, 0.3}, {44718, 7, 0.3}, {45661, 7, 0.3}, {47176, 1.5, 0.3},
                           {47627, 3, 0.3}, {48300, 5, 0.3}, {50024, 2, 0.3}, {51149, 60, 1.0}};
    double t = 0;
    for (const R& q : rs) t += q.t * box(r, q.c - 0.5 * q.w, q.c + 0.5 * q.w);
    return t;
  }
  double t = 0;
  t += 0.0003 * box(r, 40900, 42900);   // Galle
  t += 0.005 * box(r, 53150, 53250);    // Le Verrier
  t += 0.003 * box(r, 57150, 57250);    // Arago
  t += 0.04 * box(r, 62915, 62950);     // Adams
  return t;
}

// Radiance (units where a Lambert planet is albedo x E x cos) of a slab of normal optical depth tau_n with scattering albedo A, irradiance E.
// mu_s, mu_v: |cosines| of the sun and view directions with the ring normal.
//   same side as the Sun:  L = A E mu_s (1 - exp(-tau (1/mu_s + 1/mu_v)))   thin slab: proportional to the column along both paths; thick slab:
//                          a Lambert surface of albedo A (the directional-hemispherical albedo never exceeds A)
//   opposite side:         light scattered forward through the slab: L = A E mu_s/(mu_s - mu_v) (exp(-tau/mu_s) - exp(-tau/mu_v))
// Not a fit to Cassini phase curves (real rings scatter strongly back and forward); a bounded, energy-respecting model with the right limits.
inline double radiance(double A, double E, double tau_n, double mu_s, double mu_v, bool same_side) {
  mu_s = std::max(mu_s, 1e-4); mu_v = std::max(mu_v, 1e-4);
  if (same_side) return A * E * mu_s * (1.0 - std::exp(-tau_n * (1.0 / mu_s + 1.0 / mu_v)));
  const double d = mu_s - mu_v;
  if (std::abs(d) < 0.02) {  // (g(mu_s) - g(mu_v)) / (mu_s - mu_v) -> g'(m) at the midpoint, error O(d^2): avoids the cancellation
    const double m = 0.5 * (mu_s + mu_v);
    return A * E * mu_s * (tau_n / (m * m)) * std::exp(-tau_n / m);
  }
  return A * E * mu_s / d * (std::exp(-tau_n / mu_s) - std::exp(-tau_n / mu_v));
}

}  // namespace ohop::rings
