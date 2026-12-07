// Blackbody colour and the Doppler table: chromaticities against the published Planckian locus, the invariance of I_nu / nu^3 (a Doppler
// shift of a blackbody IS a blackbody), the Rayleigh-Jeans and Wien limits, and the inverse colour-temperature map.
#include <cmath>
#include <doctest/doctest.h>

#include "ohop/blackbody_colour.hpp"

using namespace ohop;
using namespace ohop::bb;

TEST_CASE("chromaticity of blackbodies matches the published Planckian locus (CIE A 2856 K, 5000 K, 6500 K, 10000 K)") {
  struct C { double T, x, y; };
  const C ref[] = {{2856, 0.4476, 0.4074}, {5000, 0.3451, 0.3516}, {6500, 0.3135, 0.3237}, {10000, 0.2807, 0.2884}};
  for (const C& c : ref) {
    const XYZ v = xyz(c.T);
    const double s = v.x + v.y + v.z;
    INFO("T = " << c.T);
    CHECK(std::abs(v.x / s - c.x) < 3e-3);
    CHECK(std::abs(v.y / s - c.y) < 3e-3);
  }
}

TEST_CASE("Doppler shifting a blackbody gives the blackbody at D T: B_nu'(T') = D^3 B_nu(nu'/D) with T' = D T") {
  const double h = 6.62607015e-34, c = 299792458.0, k = 1.380649e-23, T = 5772;
  auto B = [&](double nu, double Tk) { return 2 * h * nu * nu * nu / (c * c) / std::expm1(h * nu / (k * Tk)); };
  for (const double D : {0.1, 0.7, 1.0, 3.0, 70.0}) {
    for (const double nu : {2e14, 5e14, 1e15, 3e15}) {
      const double lhs = D * D * D * B(nu / D, T);  // intensity transformation: I'_{nu'} = D^3 I_nu at nu = nu' / D
      CHECK(lhs / B(nu, D * T) == doctest::Approx(1.0).epsilon(1e-12));
    }
  }
}

TEST_CASE("table: ratio is 1 at D = 1; Rayleigh-Jeans slope 1 when blueshifted far above the visible; Wien collapse when redshifted") {
  const auto t = make_doppler_table();
  auto at = [&](int j, int i, int c) { return double(t[(size_t(j) * kNumD + size_t(i)) * 4 + size_t(c)]); };
  const int i1 = int(std::lround((0.0 - kLogDMin) / (kLogDMax - kLogDMin) * (kNumD - 1)));
  for (int j = 0; j < kNumT; j += 9) for (int c = 0; c < 3; ++c) CHECK(std::abs(at(j, i1, c)) < 1e-6);  // log10 ratio ~ 0 (D = 1 is a grid node)
  // hot sky pixel (T0 = 3e4 K), D from 10 to 1000: all of the visible band is on the Rayleigh-Jeans tail, ratio ∝ D
  const int j = kNumT - 8;
  const int ia = int(std::lround((1.0 - kLogDMin) / (kLogDMax - kLogDMin) * (kNumD - 1))), ib = int(std::lround((3.0 - kLogDMin) / (kLogDMax - kLogDMin) * (kNumD - 1)));
  const double slope = (at(j, ib, 1) - at(j, ia, 1)) / ((kLogDMax - kLogDMin) * (ib - ia) / (kNumD - 1));
  CHECK(slope == doctest::Approx(1.0).epsilon(0.03));  // exactly 1 only for h nu << k T; the first correction is +h nu / 2 k T (~ +0.9 % here)
  // Sun-like (T0 = 5772) redshifted by D = 0.1 (577 K): the visible band is almost empty (> 10 orders of magnitude down in blue)
  const int js = int(std::lround((std::log10(5772.0) - kLogTMin) / (kLogTMax - kLogTMin) * (kNumT - 1)));
  const int id = int(std::lround((-1.0 - kLogDMin) / (kLogDMax - kLogDMin) * (kNumD - 1)));
  CHECK(at(js, id, 2) < -10);
  CHECK(at(js, id, 0) > at(js, id, 2));  // red survives longest
}

TEST_CASE("inverse map: the colour ratio R/B of a blackbody gives back its temperature (1 % in T where R/B is in range)") {
  const auto t = make_doppler_table();
  int checked = 0;
  for (const double T : {1500.0, 2856.0, 5772.0, 9000.0, 15000.0, 40000.0}) {
    const RGB c = rgb_abs(T);
    if (c.b <= 0) continue;  // out of the sRGB gamut at low temperature
    const double q = std::log2(c.r / c.b);
    if (q < kQMin || q > kQMax) continue;
    const double f = (q - kQMin) / (kQMax - kQMin) * (kNumQ - 1);
    const int i = std::min(kNumQ - 2, int(f));
    const double lt = double(t[(size_t(kNumT) * kNumD + size_t(i)) * 4]) * (1 - (f - i)) + double(t[(size_t(kNumT) * kNumD + size_t(i + 1)) * 4]) * (f - i);
    INFO("T = " << T);
    CHECK(std::abs(std::pow(10.0, lt) / T - 1) < 0.01);
    ++checked;
  }
  CHECK(checked >= 4);  // not vacuous
}
