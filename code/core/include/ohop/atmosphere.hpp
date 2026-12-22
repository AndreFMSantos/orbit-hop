#pragma once
// Single-scattering atmospheres (Rayleigh + Mie) for Earth, Mars, Venus and Titan, integrated along the view ray with a nested sun-ray integral.
// The GPU shader (scene.frag) implements the same algorithm with the same sample counts; this is the CPU reference and holds the data.
//   Earth: Rayleigh beta (5.8, 13.5, 33.1) e-6 /m at sea level, scale height 8 km; aerosol (Mie) 3.996e-6 /m, scale height 1.2 km, g = 0.76,
//          extinction = scattering / 0.9; ozone absorption (0.650, 1.881, 0.085) e-6 /m at the peak of a layer 10-40 km (tent, 25 km)
//          (Bruneton & Neyret 2008, Bruneton 2017, Hillaire 2020 values).
//   Mars:  thin CO2 (density ~1 % of Earth's, Rayleigh ~2.5x per unit density), 11.1 km scale height, dust optical depth ~0.5 absorbing in the blue
//          (measured single-scattering albedos, see for_body).
//   Venus, Titan: representative haze layers (structure not fitted), their absorption FITTED so that the disc's geometric albedo matches published
//          values (see for_body; core/tests/test_atmosphere.cpp checks it).
// Multiple scattering (all orders) after Hillaire 2020, "A Scalable and Production Ready Sky and Atmosphere Rendering Technique" (EGSR):
//   a transmittance LUT T(r, mu) to the top of the atmosphere (Bruneton 2017 parameterisation) and a multiple-scattering LUT Psi(r, mu_s): the
//   luminance of every order above the first, isotropic phase, the infinite series summed as L2 / (1 - f_ms), the ground (Lambert) included.
//   The view ray then adds sigma_s Psi to the single-scattering source. The LUTs are built here in double and uploaded as they are (rounded to half
//   precision, the GPU format); integrate_lut is the CPU twin of the shader. Checked against a Monte Carlo of every order (core/tests/atmosphere_mc.hpp).
// Units: metres. Radiance units as in the rest of the renderer (a Lambert planet is albedo x E x cos; E relative to 1 au at the body).
#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>
#include <vector>

#include "half.hpp"

#include "vec3.hpp"

namespace ohop::atmosphere {

struct Params {
  bool present = false;
  double H_rayleigh = 8000, H_mie = 1200, top = 100000;  // scale heights and the height of the atmosphere's upper boundary (m)
  Vec3 beta_rayleigh{5.8e-6, 13.5e-6, 33.1e-6};          // per metre at the surface
  Vec3 beta_mie{3.996e-6, 3.996e-6, 3.996e-6};           // scattering (extinction = 1.11x, ignored)
  Vec3 beta_abs{0, 0, 0};                                // absorption of the haze layer (Mie scale height): extinction only, no in-scatter
  Vec3 beta_ozone{0, 0, 0};                              // ozone absorption at the peak of its layer (Earth)
  double g = 0.76;
  Vec3 ground_albedo{0.3, 0.3, 0.3};                     // Lambert ground under the multiple scattering (the surface itself is drawn from its map)
  bool similarity = false;  // build the multiple-scattering LUT with the similarity relation (optically thick, forward-scattering hazes; see make_luts)
};

constexpr double kOzoneCentre = 25e3, kOzoneHalfWidth = 15e3;  // the ozone layer: 0 below 10 km and above 40 km, 1 at 25 km
inline double ozone_density(double h) { return std::max(0.0, 1.0 - std::abs(h - kOzoneCentre) / kOzoneHalfWidth); }

inline Params for_body(std::string_view name) {
  Params p;
  if (name == "earth") {
    p.present = true;
    p.beta_abs = Vec3{0.444e-6, 0.444e-6, 0.444e-6};      // aerosol absorption: extinction 4.44e-6 = scattering / 0.9
    p.beta_ozone = Vec3{0.650e-6, 1.881e-6, 0.085e-6};    // Chappuis band: absorbs green and red, not blue (the blue of the twilight zenith)
    return p;
  }
  if (name == "mars") {
    p.present = true; p.H_rayleigh = 11100; p.H_mie = 11100; p.top = 90000;
    p.beta_rayleigh = 0.025 * Vec3{5.8e-6, 13.5e-6, 33.1e-6};   // see the header comment
    // Dust: vertical extinction optical depth 0.5 (red; a moderately dusty, not a stormy, sky), nearly flat in wavelength, absorbing in the blue
    // (ferric absorption). Single-scattering albedo 0.965 / 0.904 / 0.824 and relative extinction 1 / 0.981 / 0.965 (R / G / B, band means
    // over 600-700 / 500-600 / 400-500 nm) read from Vincendon et al. 2015 (Icarus 251, arXiv 1407.2831) Fig. 2, which uses the Wolff et al.
    // 2009 refractive indices, mean of r_eff 1.2 and 1.8 um. (v2 had scattering only, falling from red to blue: tuned for one scattering order,
    // it laid a grey veil over the disc once every order was counted.)
    p.beta_mie = Vec3{4.344e-5, 3.994e-5, 3.579e-5}; p.g = 0.7;
    p.beta_abs = Vec3{1.564e-6, 4.217e-6, 7.643e-6};
    p.ground_albedo = Vec3{0.564, 0.171, 0.110};  // mean of the drawn surface (8k_mars.jpg, linear, scaled to albedo 0.25 like the shader)
    // Similarity build: plain Hillaire sends the forward-scattered (downward) diffuse light back up isotropically, 3x the Monte Carlo over a
    // black ground, and misses the ground's light scattered forward towards the sky over a bright one: total radiance at the disc centre 45 %
    // off at worst (rgb, sun at 0-70 deg) against -14.5 to -1 % with similarity (core/tests/test_atmosphere.cpp).
    p.similarity = true;
    return p;
  }
  if (name == "venus") {
    p.present = true; p.H_rayleigh = 15900; p.H_mie = 4000; p.top = 100000;
    p.beta_rayleigh = 0.6 * Vec3{5.8e-6, 13.5e-6, 33.1e-6};
    p.beta_mie = Vec3{1.0e-3, 9.0e-4, 5.0e-4}; p.g = 0.6;
    // Under the haze lies the cloud deck (the texture drawn is the cloud tops), nearly conservative in the visible: ground albedo 1. The haze
    // absorbs a little green and blue, fitted (2026-12-19) to the colour of Venus's geometric albedo, R 0.708 / V 0.689 / B 0.658 (Mallama,
    // Krobusek & Pavlov 2017, Icarus 282, Table 7): ratios 0.973 and 0.929 reproduced to 0.001; the absolute level comes out 0.953 of it
    // (p = 0.675 / 0.657 / 0.627), not fitted. Plain Hillaire, not the similarity build: over this bright deck it is the closer one to the Monte
    // Carlo (total radiance at the disc centre within 7.5 %, the similarity build 39 % off; core/tests/test_atmosphere.cpp).
    p.beta_abs = Vec3{0.0, 1.196e-6, 2.008e-6};
    p.ground_albedo = Vec3{1.0, 1.0, 1.0};
    return p;
  }
  if (name == "titan") {
    // Opaque orange haze. Scattering alone cannot make it orange: a thick layer that only scatters returns the same colour at every wavelength
    // (and lets the blue through to the surface). The tholin haze ABSORBS blue. The absorption is fitted (2026-12-19) so that the geometric albedo
    // matches Titan's full-disc albedo (Karkoschka 1994, Icarus 111, 174-192, the PDS Atmospheres node file) averaged over 600-700 / 500-600 /
    // 400-500 nm: 0.2735 / 0.2198 / 0.1295 (R/B 2.1). The earlier hand-set values (single-scattering albedo ~0.3 in blue) gave 0.30 / 0.072 / 0.019
    // once every scattering order was counted: R/B 16, far too red.
    // Vertical scattering optical depth 4 at every wavelength, so the 938 nm-type surface map shows only faintly, as through the real haze.
    p.present = true; p.H_rayleigh = 21000; p.H_mie = 40000; p.top = 300000;
    p.beta_rayleigh = Vec3{0.5e-6, 1.5e-6, 4.0e-6};
    p.beta_mie = Vec3{1.0e-4, 1.0e-4, 1.0e-4}; p.g = 0.5;
    p.beta_abs = Vec3{5.113e-6, 9.70e-6, 2.561e-5};
    p.ground_albedo = Vec3{0.2, 0.2, 0.2};
    p.similarity = true;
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
    tau = tau + (ds * rr) * p.beta_rayleigh + (ds * rm) * (p.beta_mie + p.beta_abs) + (ds * ozone_density(hm)) * p.beta_ozone;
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
    tau_view = tau_view + (ds * rr) * p.beta_rayleigh + (ds * rm) * (p.beta_mie + p.beta_abs) + (ds * ozone_density(hm)) * p.beta_ozone;
    Vec3 tau_sun;
    if (!optical_depth(p, R, x, sun, N_sun, tau_sun)) continue;       // the planet shadows this point
    const Vec3 att{std::exp(-(tau_view.x + tau_sun.x)), std::exp(-(tau_view.y + tau_sun.y)), std::exp(-(tau_view.z + tau_sun.z))};
    const Vec3 sc = (rr * pr) * p.beta_rayleigh + (rm * pm) * p.beta_mie;
    r.inscatter = r.inscatter + (M_PI * E * ds) * Vec3{sc.x * att.x, sc.y * att.y, sc.z * att.z};
  }
  r.transmittance = {std::exp(-tau_view.x), std::exp(-tau_view.y), std::exp(-tau_view.z)};
  return r;
}

// ---- LUTs (Hillaire 2020) ----------------------------------------------------------------------------------------------------------------------

constexpr int kTransW = 256, kTransH = 64, kMsN = 32;
constexpr std::array<std::string_view, 4> kLutBodies{"earth", "mars", "venus", "titan"};  // layer order of the GPU LUT arrays
inline int lut_layer(std::string_view name) {
  for (size_t i = 0; i < kLutBodies.size(); ++i) if (kLutBodies[i] == name) return int(i);
  return -1;
}

struct Luts {
  double R = 0, Rt = 0;     // planet radius and top of the atmosphere (m)
  std::vector<float> trans; // kTransW x kTransH RGBA (a = 0): OPTICAL DEPTH to the top (interpolated, then exp(-tau): far smoother than the
                            // transmittance where it falls steeply); values rounded to half precision like the GPU texture
  std::vector<float> ms;    // kMsN x kMsN RGBA (a = 0): Psi for E = 1
};

inline Vec3 extinction(const Params& p, double h) {
  return std::exp(-h / p.H_rayleigh) * p.beta_rayleigh + std::exp(-h / p.H_mie) * (p.beta_mie + p.beta_abs) + ozone_density(h) * p.beta_ozone;
}
inline Vec3 vexp(Vec3 v) { return {std::exp(v.x), std::exp(v.y), std::exp(v.z)}; }
inline Vec3 vmul(Vec3 a, Vec3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
// integral over a segment of length dt of exp(-ext t) dt, per channel (the analytic integration of a constant source, Hillaire 2020 sec. 5.1)
inline Vec3 seg_weight(Vec3 ext, double dt) {
  auto one = [dt](double e) { const double x = e * dt; return x < 1e-4 ? dt * (1 - 0.5 * x) : (1 - std::exp(-x)) / e; };
  return {one(ext.x), one(ext.y), one(ext.z)};
}

// Bruneton 2017: x_r = rho / H, x_mu = (d - d_min) / (d_max - d_min), mapped to texel centres
inline void trans_uv(double R, double Rt, double r, double mu, double& u, double& v) {
  const double H = std::sqrt(Rt * Rt - R * R), rho = std::sqrt(std::max(r * r - R * R, 0.0));
  const double d = std::max(0.0, -r * mu + std::sqrt(std::max(r * r * (mu * mu - 1) + Rt * Rt, 0.0)));
  const double dmin = Rt - r, dmax = rho + H;
  const double xmu = dmax > dmin ? (d - dmin) / (dmax - dmin) : 0.0, xr = rho / H;
  u = 0.5 / kTransW + xmu * (1 - 1.0 / kTransW);
  v = 0.5 / kTransH + xr * (1 - 1.0 / kTransH);
}

// bilinear lookup as a GPU sampler does it (texel centres at (i + 0.5) / n, clamp to edge)
inline Vec3 bilinear(const std::vector<float>& t, int w, int h, double u, double v) {
  const double x = u * w - 0.5, y = v * h - 0.5;
  const int x0 = int(std::floor(x)), y0 = int(std::floor(y));
  const double fx = x - x0, fy = y - y0;
  auto at = [&](int i, int j) {
    i = std::clamp(i, 0, w - 1); j = std::clamp(j, 0, h - 1);
    const float* q = &t[4 * (size_t(j) * w + i)];
    return Vec3{q[0], q[1], q[2]};
  };
  return (1 - fy) * ((1 - fx) * at(x0, y0) + fx * at(x0 + 1, y0)) + fy * ((1 - fx) * at(x0, y0 + 1) + fx * at(x0 + 1, y0 + 1));
}

// transmittance from height r (m from the centre) along zenith cosine mu to the top; 0 when the ray meets the planet
inline Vec3 lut_transmittance(const Luts& L, double r, double mu) {
  if (r > L.R && mu < -std::sqrt(std::max(0.0, 1 - L.R * L.R / (r * r)))) return {0, 0, 0};
  double u, v;
  trans_uv(L.R, L.Rt, std::min(r, L.Rt), mu, u, v);
  return vexp(-1.0 * bilinear(L.trans, kTransW, kTransH, u, v));
}
inline Vec3 lut_ms(const Luts& L, double r, double mu_s) {
  return bilinear(L.ms, kMsN, kMsN, 0.5 * mu_s + 0.5, (r - L.R) / (L.Rt - L.R));
}

inline float half_round(double x) { return half_to_float(float_to_half(float(x))); }

// Multiple-scattering LUT. Hillaire's isotropic-phase, infinite-series estimate assumes an Earth-like medium. With forward-peaked aerosols in
// quantity it sends back up, isotropically, diffuse light that really travels on downwards: Titan's haze (vertical optical depth 4, g 0.5) came
// out about +40 % against the Monte Carlo, Mars's dust (0.5, g 0.7) 3x over a black ground. There (Params::similarity) the LUT is built with the
// similarity relation (van de Hulst; the delta-isotropic transport approximation behind delta-Eddington): the forward fraction g of the Mie
// scattering is treated as unscattered, so the diffuse field sees the scattering sigma_M (1 - g) and the extinction sigma_t - g sigma_M, the
// sunlight driving it included. The surface term (the ground seen directly) keeps the true transmittances: giving it the scaled ones too
// overshot by 30-67 % on Mars. Venus, over its bright deck, is closer without it (for_body says which body uses which, with the numbers).
// One change to Hillaire's transfer f_ms: it also counts the ground (a ray that meets it returns A T of an isotropic unit field). Without it the
// series loses every order that bounces through the ground: a conservative haze over a white ground (Venus over its cloud deck) returned 0.44 of
// the Monte Carlo's I/F at the disc centre, 0.66-0.85 with it; Earth's nadir in-scatter went from -3..-5 % to +1..+3 % (sun at 0, 40, 80 deg).
inline Luts make_luts(const Params& p, double R);
inline Luts make_transmittance(const Params& p, double R) {
  Luts L;
  L.R = R;
  L.Rt = R + p.top;
  const double H = std::sqrt(L.Rt * L.Rt - R * R);
  L.trans.assign(size_t(kTransW) * kTransH * 4, 0.0f);
  for (int j = 0; j < kTransH; ++j)
    for (int i = 0; i < kTransW; ++i) {
      const double xmu = double(i) / (kTransW - 1), xr = double(j) / (kTransH - 1);
      const double rho = H * xr, r = std::sqrt(rho * rho + R * R), dmin = L.Rt - r, dmax = rho + H, d = dmin + xmu * (dmax - dmin);
      const double mu = d <= 0 ? 1.0 : std::clamp((H * H - rho * rho - d * d) / (2 * r * d), -1.0, 1.0);
      const Vec3 x{0, 0, r}, w{std::sqrt(1 - mu * mu), 0, mu};
      constexpr int N = 256;
      const double dt = d / N;
      Vec3 tau{0, 0, 0};
      for (int k = 0; k < N; ++k) tau = tau + dt * extinction(p, norm(x + ((k + 0.5) * dt) * w) - R);
      float* q = &L.trans[4 * (size_t(j) * kTransW + i)];
      q[0] = half_round(std::min(tau.x, 60000.0)); q[1] = half_round(std::min(tau.y, 60000.0)); q[2] = half_round(std::min(tau.z, 60000.0));
    }
  return L;
}

inline Luts make_luts(const Params& p, double R) {
  Luts L = make_transmittance(p, R);
  Params ps = p;  // the medium the diffuse field sees
  if (p.similarity) ps.beta_mie = (1 - p.g) * p.beta_mie;
  const Luts Ls = p.similarity ? make_transmittance(ps, R) : Luts{};
  const Luts& Lsun = p.similarity ? Ls : L;
  // multiple scattering: for each (r, mu_s), 64 directions on the sphere, 40 steps each (Hillaire: 64 directions, 20 steps)
  L.ms.assign(size_t(kMsN) * kMsN * 4, 0.0f);
  for (int j = 0; j < kMsN; ++j)
    for (int i = 0; i < kMsN; ++i) {
      const double r = R + (L.Rt - R) * (j + 0.5) / kMsN, mu_s = -1 + 2 * (i + 0.5) / kMsN;
      const Vec3 x{0, 0, r}, sun{std::sqrt(std::max(0.0, 1 - mu_s * mu_s)), 0, mu_s};
      Vec3 L2{0, 0, 0}, fms{0, 0, 0};
      for (int a = 0; a < 8; ++a)
        for (int b = 0; b < 8; ++b) {
          const double th = 2 * M_PI * (a + 0.5) / 8, cph = 1 - 2 * (b + 0.5) / 8, sph = std::sqrt(1 - cph * cph);
          const Vec3 w{std::cos(th) * sph, std::sin(th) * sph, cph};
          const double bb = dot(x, w);
          double t_end = -bb + std::sqrt(std::max(0.0, bb * bb - (r * r - L.Rt * L.Rt)));
          const double dg = bb * bb - (r * r - R * R);
          bool ground = false;
          if (dg > 0 && -bb - std::sqrt(dg) > 0) { t_end = -bb - std::sqrt(dg); ground = true; }
          constexpr int N = 40;
          const double dt = t_end / N;
          Vec3 T{1, 1, 1}, Lw{0, 0, 0}, fw{0, 0, 0};
          for (int k = 0; k < N; ++k) {
            const Vec3 y = x + ((k + 0.5) * dt) * w;
            const double ry = norm(y), h = ry - R;
            const Vec3 ext = extinction(ps, h);
            const Vec3 sc = std::exp(-h / ps.H_rayleigh) * ps.beta_rayleigh + std::exp(-h / ps.H_mie) * ps.beta_mie;
            const Vec3 Ts = lut_transmittance(Lsun, ry, dot(y, sun) / ry);
            const Vec3 sw = vmul(T, seg_weight(ext, dt));
            Lw = Lw + 0.25 * vmul(vmul(Ts, sc), sw);  // pi x E (E = 1) x isotropic phase 1 / (4 pi)
            fw = fw + vmul(sc, sw);
            T = vmul(T, vexp(-dt * ext));
          }
          if (ground) {
            const Vec3 g = x + t_end * w, n = normalize(g);
            const double cs = dot(n, sun);
            if (cs > 0) Lw = Lw + cs * vmul(p.ground_albedo, vmul(T, lut_transmittance(Lsun, R, cs)));
            fw = fw + vmul(p.ground_albedo, T);  // the ground returns A of an isotropic unit field (Lambert), seen through T (see make_luts)
          }
          L2 = L2 + (1.0 / 64) * Lw;   // integral over the sphere x isotropic phase = mean over the 64 directions
          fms = fms + (1.0 / 64) * fw;
        }
      float* q = &L.ms[4 * (size_t(j) * kMsN + i)];
      q[0] = half_round(L2.x / (1 - fms.x)); q[1] = half_round(L2.y / (1 - fms.y)); q[2] = half_round(L2.z / (1 - fms.z));
    }
  return L;
}

// The view ray with the LUTs (the shader's algorithm): N steps between t0 and t1, each integrated analytically for its constant medium; the Sun's
// transmittance from the LUT (0 in the planet's shadow); multiple = false leaves out Psi (single scattering only). A ray that ends on the ground
// (ground = true) gets steps that shrink towards it, t_k = t0 + (t1 - t0) (1 - (1 - k / N)^2): the densest layers are there (Earth's aerosols,
// 1.2 km scale height, fell inside one 6 km step; nadir in-scatter 5-7 % low with uniform steps, 3-4 % with these, 2-3 % converged).
inline double step_edge(double t0, double t1, int k, int N, bool ground) {
  const double s = double(k) / N;
  return t0 + (t1 - t0) * (ground ? 1 - (1 - s) * (1 - s) : s);
}
inline Result integrate_lut(const Params& p, const Luts& L, Vec3 cam, Vec3 d, double t0, double t1, Vec3 sun, double E, int N = 16, bool multiple = true, bool ground = false) {
  Result r;
  const double cs = dot(d, sun);
  const double pr = rayleigh_phase(cs), pm = mie_phase(cs, p.g);
  Vec3 T{1, 1, 1};
  for (int k = 0; k < N; ++k) {
    const double a = step_edge(t0, t1, k, N, ground), b = step_edge(t0, t1, k + 1, N, ground), ds = b - a;
    const Vec3 x = cam + (0.5 * (a + b)) * d;
    const double rx = norm(x), h = rx - L.R;
    const double rr = std::exp(-h / p.H_rayleigh), rm = std::exp(-h / p.H_mie);
    const Vec3 ext = extinction(p, h);
    const double mu_s = dot(x, sun) / rx;
    Vec3 src = (M_PI * E) * vmul(lut_transmittance(L, rx, mu_s), (rr * pr) * p.beta_rayleigh + (rm * pm) * p.beta_mie);
    if (multiple) src = src + E * vmul(rr * p.beta_rayleigh + rm * p.beta_mie, lut_ms(L, rx, mu_s));
    r.inscatter = r.inscatter + vmul(vmul(T, seg_weight(ext, ds)), src);
    T = vmul(T, vexp(-ds * ext));
  }
  r.transmittance = T;
  return r;
}

// Geometric albedo of the planet with this atmosphere (rgb): the disc-averaged I/F at full phase (Sun behind the observer), the shell outside the
// solid disc included, divided by the area of the solid disc. The surface is a grey Lambert of albedo `surface_albedo`, lit and seen through the
// atmosphere. At full phase the picture is symmetric about the line of sight, so it is an integral over the impact parameter b (2 pi b db).
inline Vec3 geometric_albedo(const Params& p, const Luts& L, Vec3 surface_albedo, int n = 400) {
  const double R = L.R, Rt = L.Rt, D = 1e4 * R;
  const Vec3 cam{D, 0, 0}, sun{1, 0, 0};
  Vec3 sum{0, 0, 0};
  const double db = Rt / n;
  for (int k = 0; k < n; ++k) {
    const double b = (k + 0.5) * db;
    const Vec3 d = normalize(Vec3{-D, b, 0});  // parallel rays: the camera is 10^4 radii away
    const double tb = dot(cam, d), hh = dot(cam, cam) - tb * tb;
    const double half = std::sqrt(std::max(0.0, Rt * Rt - hh));
    double t0 = -tb - half, t1 = -tb + half;
    const bool ground = hh < R * R;
    Vec3 surf{0, 0, 0};
    if (ground) {
      t1 = -tb - std::sqrt(R * R - hh);
      const Vec3 nrm = (1.0 / R) * (cam + t1 * d);
      const double mu = dot(nrm, sun);
      surf = std::max(mu, 0.0) * vmul(surface_albedo, lut_transmittance(L, R, mu));
    }
    const Result r = integrate_lut(p, L, cam, d, t0, t1, sun, 1.0, 16, true, ground);
    sum = sum + (2 * M_PI * b * db) * (vmul(surf, r.transmittance) + r.inscatter);
  }
  return (1.0 / (M_PI * R * R)) * sum;
}
inline Vec3 geometric_albedo(const Params& p, const Luts& L, double surface_albedo, int n = 400) {
  return geometric_albedo(p, L, Vec3{surface_albedo, surface_albedo, surface_albedo}, n);
}

}  // namespace ohop::atmosphere
