#pragma once
// Colour of blackbody radiation and the Doppler colour table.
//
// A Doppler factor D maps a blackbody of temperature T to one of temperature D T with NO extra amplitude (I_nu / nu^3 is invariant, so
// B_nu(T) -> B_nu(D T) exactly); the bolometric radiance scales as D^4, the radiance inside the visible band as whatever the Planck curve at D T
// puts there (~D in the Rayleigh-Jeans regime, a collapse in the Wien tail). The table holds, per channel of linear sRGB,
//     log10( rgb_abs(D T0) / rgb_abs(T0) )
// for D in [1e-3, 1e3] and T0 in [1e3, 5e4] K, plus the inverse map from the colour ratio R/B to T0 (used to give each pixel of the sky map a
// colour temperature: an approximation, because a real star field is a mixture of spectra, not one blackbody per pixel).
// CIE 1931 colour matching functions: multi-lobe Gaussian fit of Wyman, Sloan and Shirley (2013), JCGT 2(2), good to ~1 %.
#include <algorithm>
#include <cmath>
#include <vector>

namespace ohop::bb {

struct XYZ { double x, y, z; };
struct RGB { double r, g, b; };

inline double lobe(double l, double mu, double s1, double s2) {
  const double t = (l - mu) / (l < mu ? s1 : s2);
  return std::exp(-0.5 * t * t);
}
inline XYZ cmf(double nm) {
  return {1.056 * lobe(nm, 599.8, 37.9, 31.0) + 0.362 * lobe(nm, 442.0, 16.0, 26.7) - 0.065 * lobe(nm, 501.1, 20.4, 26.2),
          0.821 * lobe(nm, 568.8, 46.9, 40.5) + 0.286 * lobe(nm, 530.9, 16.3, 31.1),
          1.217 * lobe(nm, 437.0, 11.8, 36.0) + 0.681 * lobe(nm, 459.0, 26.0, 13.8)};
}

// Planck spectral radiance (W sr^-1 m^-3) at wavelength nm and temperature T
inline double planck(double nm, double T) {
  constexpr double h = 6.62607015e-34, c = 299792458.0, k = 1.380649e-23;
  const double l = nm * 1e-9, x = h * c / (l * k * T);
  if (x > 700) return 0;
  return 2 * h * c * c / (l * l * l * l * l) / std::expm1(x);
}

// absolute (unnormalised) XYZ of a blackbody: integral of B_lambda times the colour matching functions, 1 nm steps, 360-830 nm
inline XYZ xyz(double T) {
  XYZ s{0, 0, 0};
  for (int nm = 360; nm <= 830; ++nm) {
    const double b = planck(nm, T);
    const XYZ c = cmf(nm);
    s.x += b * c.x; s.y += b * c.y; s.z += b * c.z;
  }
  return s;
}

inline RGB to_linear_srgb(XYZ c) {
  return {3.2404542 * c.x - 1.5371385 * c.y - 0.4985314 * c.z, -0.9692660 * c.x + 1.8760108 * c.y + 0.0415560 * c.z,
          0.0556434 * c.x - 0.2040259 * c.y + 1.0572252 * c.z};
}
inline RGB rgb_abs(double T) { return to_linear_srgb(xyz(T)); }

constexpr int kNumD = 257, kNumT = 64, kNumQ = 256;  // 257: log10 D = 0 is a node
constexpr double kLogDMin = -3, kLogDMax = 3, kLogTMin = 3.0, kLogTMax = 4.69897;  // D 1e-3..1e3, T0 1e3..5e4 K
constexpr double kQMin = -3, kQMax = 3;                                             // log2(R/B)

// RGBA32F rows of kNumD texels: kNumT rows of log10 ratios (rgb), then one row with log10(T0) as a function of q = log2(R/B) in .r
inline std::vector<float> make_doppler_table() {
  std::vector<float> t(size_t(kNumD) * size_t(kNumT + 1) * 4, 0.f);
  for (int j = 0; j < kNumT; ++j) {
    const double T0 = std::pow(10.0, kLogTMin + (kLogTMax - kLogTMin) * j / (kNumT - 1));
    const RGB base = rgb_abs(T0);
    for (int i = 0; i < kNumD; ++i) {
      const double D = std::pow(10.0, kLogDMin + (kLogDMax - kLogDMin) * i / (kNumD - 1));
      const RGB s = rgb_abs(D * T0);
      auto lr = [](double a, double b) { return float(std::log10(std::max(a, 1e-30) / std::max(b, 1e-30))); };
      float* p = &t[(size_t(j) * kNumD + size_t(i)) * 4];
      p[0] = lr(s.r, base.r); p[1] = lr(s.g, base.g); p[2] = lr(s.b, base.b);
    }
  }
  // inverse: q = log2(R/B) of the blackbody at T (monotonic decreasing in T), tabulated by scanning T and inverted by interpolation
  std::vector<double> qs, ls;
  for (int k = 0; k <= 400; ++k) {
    const double lt = 2.7 + (kLogTMax + 0.3 - 2.7) * k / 400.0;
    const RGB c = rgb_abs(std::pow(10.0, lt));
    qs.push_back(std::log2(std::max(c.r, 1e-30) / std::max(c.b, 1e-30)));
    ls.push_back(lt);
  }
  for (int i = 0; i < kNumQ; ++i) {
    const double q = kQMin + (kQMax - kQMin) * i / (kNumQ - 1);
    // qs decreases with k; clamp outside the range
    double lt = q >= qs.front() ? ls.front() : ls.back();
    for (size_t k = 1; k < qs.size(); ++k)
      if (q <= qs[k - 1] && q >= qs[k]) { lt = ls[k - 1] + (ls[k] - ls[k - 1]) * (qs[k - 1] - q) / (qs[k - 1] - qs[k]); break; }
    t[(size_t(kNumT) * kNumD + size_t(i)) * 4] = float(lt);
  }
  return t;
}

}  // namespace ohop::bb
