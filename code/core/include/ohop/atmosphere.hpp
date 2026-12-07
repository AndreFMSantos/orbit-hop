#pragma once
// Single-scattering atmospheres (Rayleigh + Mie) for Earth, Mars, Venus and Titan, integrated along the view ray with a nested sun-ray integral.
// The GPU shader (scene.frag) implements the same algorithm with the same sample counts; this is the CPU reference and holds the data.
//   Earth: Rayleigh beta (5.8, 13.5, 33.1) e-6 /m at sea level, scale height 8 km; aerosol (Mie) 3.996e-6 /m, scale height 1.2 km, g = 0.76
//          (Bruneton & Neyret 2008 / Nishita 1993 values).
//   Mars:  thin CO2 (density ~1 % of Earth's, Rayleigh ~2.5x per unit density), 11.1 km scale height, dust optical depth ~0.5 (butterscotch tint).
//   Venus, Titan: REPRESENTATIVE haze layers (thick, yellowish / orange) so that the limb and the cloud tops look right; not fitted to data.
// Units: metres. Radiance units as in the rest of the renderer (a Lambert planet is albedo x E x cos; E relative to 1 au at the body).
#include <cmath>
#include <string_view>

#include "vec3.hpp"

namespace ohop::atmosphere {

struct Params {
  bool present = false;
  double H_rayleigh = 8000, H_mie = 1200, top = 100000;  // scale heights and the height of the atmosphere's upper boundary (m)
  Vec3 beta_rayleigh{5.8e-6, 13.5e-6, 33.1e-6};          // per metre at the surface
  Vec3 beta_mie{3.996e-6, 3.996e-6, 3.996e-6};           // scattering (extinction = 1.11x, ignored)
  Vec3 beta_abs{0, 0, 0};                                // absorption of the haze layer (Mie scale height): extinction only, no in-scatter
  double g = 0.76;
};

inline Params for_body(std::string_view name) {
  Params p;
  if (name == "earth") { p.present = true; return p; }
  if (name == "mars") {
    p.present = true; p.H_rayleigh = 11100; p.H_mie = 11100; p.top = 90000;
    p.beta_rayleigh = 0.025 * Vec3{5.8e-6, 13.5e-6, 33.1e-6};   // see the header comment
    p.beta_mie = Vec3{4.5e-5, 3.6e-5, 2.7e-5}; p.g = 0.7;
    return p;
  }
  if (name == "venus") {
    p.present = true; p.H_rayleigh = 15900; p.H_mie = 4000; p.top = 100000;
    p.beta_rayleigh = 0.6 * Vec3{5.8e-6, 13.5e-6, 33.1e-6};
    p.beta_mie = Vec3{1.0e-3, 9.0e-4, 5.0e-4}; p.g = 0.6;
    return p;
  }
  if (name == "titan") {
    // Opaque orange haze. Scattering alone cannot make it orange: a thick layer that only scatters returns the same colour at every wavelength
    // (and lets the blue through to the surface). The tholin haze ABSORBS blue: single-scattering albedo about 0.97 (red), 0.65 (green), 0.3 (blue),
    // which gives a reflectance of about 0.61 / 0.16 / 0.05 for a thick layer (two-stream, g = 0.5): orange-brown, luminance near Titan's Bond albedo 0.27.
    // Vertical scattering optical depth 4 at every wavelength, so the 938 nm-type surface map shows only faintly (about 2 % of the red light), as through the real haze.
    p.present = true; p.H_rayleigh = 21000; p.H_mie = 40000; p.top = 300000;
    p.beta_rayleigh = Vec3{0.5e-6, 1.5e-6, 4.0e-6};
    p.beta_mie = Vec3{1.0e-4, 1.0e-4, 1.0e-4}; p.g = 0.5;
    p.beta_abs = Vec3{3.1e-6, 5.4e-5, 2.33e-4};
    return p;
  }
  return p;
}

inline double rayleigh_phase(double c) { return 3.0 / (16.0 * M_PI) * (1.0 + c * c); }
inline double mie_phase(double c, double g) { return 3.0 / (8.0 * M_PI) * ((1.0 - g * g) * (1.0 + c * c)) / ((2.0 + g * g) * std::pow(1.0 + g * g - 2.0 * g * c, 1.5)); }

// optical depth (per channel) along the straight line from `from` in direction `dir` (unit) up to the sphere of radius R + top, planet radius R, N samples.
// Returns false if the line hits the planet before leaving the atmosphere.
inline bool optical_depth(const Params& p, double R, Vec3 from, Vec3 dir, int N, Vec3& tau, double* length_out = nullptr) {
  const double Ra = R + p.top;
  const double b = dot(from, dir);
  const Vec3 h = from - b * dir;
  const double disc = Ra * Ra - dot(h, h);
  tau = {0, 0, 0};
  if (disc <= 0) return true;
  const double t_exit = -b + std::sqrt(disc);
  if (t_exit <= 0) return true;
  // hits the planet?
  const double disc_p = R * R - dot(h, h);
  if (disc_p > 0 && -b - std::sqrt(disc_p) > 0 && b < 0) return false;
  const double ds = t_exit / N;
  for (int k = 0; k < N; ++k) {
    const Vec3 x = from + ((k + 0.5) * ds) * dir;
    const double hm = norm(x) - R;
    const double rr = std::exp(-hm / p.H_rayleigh), rm = std::exp(-hm / p.H_mie);
    tau = tau + (ds * rr) * p.beta_rayleigh + (ds * rm) * (p.beta_mie + p.beta_abs);
  }
  if (length_out) *length_out = t_exit;
  return true;
}

// Radiance scattered into the view ray (camera at `cam` relative to the planet centre, unit direction `d`), between t0 and t1 along the ray.
// sun: unit vector to the Sun, E: irradiance relative to 1 au. Returns the in-scattered radiance (per channel) and the view transmittance.
struct Result { Vec3 inscatter{0, 0, 0}, transmittance{1, 1, 1}; };

inline Result integrate(const Params& p, double R, Vec3 cam, Vec3 d, double t0, double t1, Vec3 sun, double E, int N = 16, int N_sun = 6) {
  Result r;
  const double ds = (t1 - t0) / N;
  Vec3 tau_view{0, 0, 0};
  const double cs = dot(d, sun);
  const double pr = rayleigh_phase(cs), pm = mie_phase(cs, p.g);
  for (int k = 0; k < N; ++k) {
    const Vec3 x = cam + (t0 + (k + 0.5) * ds) * d;
    const double hm = norm(x) - R;
    const double rr = std::exp(-hm / p.H_rayleigh), rm = std::exp(-hm / p.H_mie);
    tau_view = tau_view + (ds * rr) * p.beta_rayleigh + (ds * rm) * (p.beta_mie + p.beta_abs);
    Vec3 tau_sun;
    if (!optical_depth(p, R, x, sun, N_sun, tau_sun)) continue;       // the planet shadows this point
    const Vec3 att{std::exp(-(tau_view.x + tau_sun.x)), std::exp(-(tau_view.y + tau_sun.y)), std::exp(-(tau_view.z + tau_sun.z))};
    const Vec3 sc = (rr * pr) * p.beta_rayleigh + (rm * pm) * p.beta_mie;
    r.inscatter = r.inscatter + (M_PI * E * ds) * Vec3{sc.x * att.x, sc.y * att.y, sc.z * att.z};
  }
  r.transmittance = {std::exp(-tau_view.x), std::exp(-tau_view.y), std::exp(-tau_view.z)};
  return r;
}

}  // namespace ohop::atmosphere
