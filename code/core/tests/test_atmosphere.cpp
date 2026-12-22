// Atmosphere oracles: the optical depth integrator against the closed form, the blue sky and red sunset, the limb glow scale, energy sanity.
#include <cmath>
#include <doctest/doctest.h>
#include <random>
#include <string>
#include <string_view>
#include <utility>

#include "ohop/atmosphere.hpp"
#include "atmosphere_mc.hpp"

using namespace ohop;
using namespace ohop::atmosphere;

TEST_CASE("vertical Rayleigh optical depth: integrator vs beta H (1 - exp(-top/H))") {
  const Params p = for_body("earth");
  const double R = 6.371e6;
  Vec3 tau;
  REQUIRE(optical_depth(p, R, {0, 0, R}, {0, 0, 1}, 256, tau));
  const double expect_rayleigh_g = p.beta_rayleigh.y * p.H_rayleigh * (1 - std::exp(-p.top / p.H_rayleigh));
  const double expect_mie = (p.beta_mie.y + p.beta_abs.y) * p.H_mie * (1 - std::exp(-p.top / p.H_mie));  // aerosol extinction = scattering / 0.9
  const double expect_ozone = p.beta_ozone.y * kOzoneHalfWidth;                                          // the tent's area: half-width x peak
  CHECK(tau.y == doctest::Approx(expect_rayleigh_g + expect_mie + expect_ozone).epsilon(2e-3));
  CHECK(p.beta_abs.y == doctest::Approx(p.beta_mie.y * (1 / 0.9 - 1)).epsilon(1e-3));
  CHECK(tau.z > tau.y);                      // blue is attenuated most
  CHECK(tau.x < tau.y);
  CHECK(expect_rayleigh_g == doctest::Approx(0.108).epsilon(0.01));  // the textbook value for green light, zenith, sea level
}

TEST_CASE("a ray towards the ground reports that it hits the planet; a grazing ray above the atmosphere has zero depth") {
  const Params p = for_body("earth");
  const double R = 6.371e6;
  Vec3 tau;
  CHECK_FALSE(optical_depth(p, R, {0, 0, R + 1000}, {0, 0, -1}, 16, tau));
  CHECK(optical_depth(p, R, {R + 2 * p.top, 0, 0}, {0, 0, 1}, 16, tau));
  CHECK(tau.y == 0);
}

TEST_CASE("the sky is blue overhead and red at the horizon with the sun low") {
  const Params p = for_body("earth");
  const double R = 6.371e6;
  const Vec3 cam{0, 0, R + 1.0};
  const Vec3 sun = normalize(Vec3{1, 0, 0.5});
  Vec3 tau;
  double len = 0;
  optical_depth(p, R, cam, {0, 0, 1}, 64, tau, &len);
  const Result up = integrate(p, R, cam, {0, 0, 1}, 0, len, sun, 1.0, 64, 16);
  CHECK(up.inscatter.z > 2.0 * up.inscatter.x);            // blue >> red in the zenith
  CHECK(up.inscatter.y > 0.01);                            // bright enough to see: a few percent of a white surface
  CHECK(up.inscatter.z < 0.5);                             // ... and never brighter than a sunlit white surface
  // transmittance of the Sun itself at the horizon: red survives, blue is gone
  Vec3 tau_h;
  double len_h = 0;
  optical_depth(p, R, cam, normalize(Vec3{1, 0, 0.02}), 512, tau_h, &len_h);
  const double Tr = std::exp(-tau_h.x), Tg = std::exp(-tau_h.y), Tb = std::exp(-tau_h.z);
  CHECK(Tr > Tg); CHECK(Tg > Tb);
  CHECK(Tb < 0.05 * Tr);
}

TEST_CASE("seen from space the limb glow falls off with the scale height and is bluest at the rim") {
  const Params p = for_body("earth");
  const double R = 6.371e6, D = 20 * R;
  const Vec3 cam{D, 0, 0}, sun{1, 0, 0};                    // sun behind the camera: full phase
  auto radiance_at_height = [&](double h) {                 // a ray that passes at height h above the surface
    const double impact = R + h;
    const double ang = std::asin(impact / D);
    const Vec3 d{-std::cos(ang), 0, std::sin(ang)};
    const double b = dot(cam, d);
    const Vec3 hv = cam - b * d;
    const double half = std::sqrt(std::max(0.0, (R + p.top) * (R + p.top) - dot(hv, hv)));
    return integrate(p, R, cam, d, -b - half, -b + half, sun, 1.0, 96, 12);
  };
  const Result r10 = radiance_at_height(10e3), r30 = radiance_at_height(30e3), r60 = radiance_at_height(60e3);
  CHECK(r10.inscatter.z > r30.inscatter.z);
  CHECK(r30.inscatter.z > r60.inscatter.z);
  // between 10 and 30 km the radiance falls by roughly exp(-20 km / 8 km) (grazing path length ~ sqrt(H) corrections make it a bit slower)
  const double ratio = r30.inscatter.z / r10.inscatter.z;
  CHECK(ratio > 0.05); CHECK(ratio < 0.7);
  CHECK(r10.inscatter.z > r10.inscatter.x);                 // blue rim
}

TEST_CASE("Mars: thin and butterscotch; Titan and Venus: optically thick hazes") {
  const double Rm = 3.3895e6;
  const Params mars = for_body("mars");
  Vec3 tau;
  optical_depth(mars, Rm, {0, 0, Rm}, {0, 0, 1}, 128, tau);
  CHECK(tau.y < 0.8);                                       // dust optical depth ~0.5
  CHECK(tau.x > tau.z);                                     // the dust is tuned to scatter red more: a butterscotch sky
  const Params titan = for_body("titan");
  optical_depth(titan, 2.5755e6, {0, 0, 2.5755e6}, {0, 0, 1}, 128, tau);
  CHECK(tau.y > 1.0);
  CHECK(tau.z > tau.x);                                     // orange haze: the tholins absorb blue (the old "red extinguished more" gave a grey disc and a blue surface)
}


// ---- multiple scattering (Hillaire 2020 LUTs) against the direct integrals and an independent Monte Carlo of every order ------------------------

namespace {
struct View { Vec3 cam, d; double t0, t1; bool ground = false; };
// camera at 20 R on +x; nadir ray (ends on the ground) or a ray passing at tangent height h above the surface (crosses the whole shell)
View nadir(double R, double top) { const double D = 20 * R; return {{D, 0, 0}, {-1, 0, 0}, D - (R + top), D - R, true}; }
View limb(double R, double top, double h) {
  const double D = 20 * R, ang = std::asin((R + h) / D);
  const Vec3 cam{D, 0, 0}, d{-std::cos(ang), 0, std::sin(ang)};
  const double b = dot(cam, d), half = std::sqrt((R + top) * (R + top) - (dot(cam, cam) - b * b));
  return {cam, d, -b - half, -b + half};
}
Vec3 sun_at_zenith_angle(double deg) { const double a = deg * M_PI / 180; return {std::cos(a), std::sin(a), 0}; }  // zenith angle at the nadir point (R, 0, 0)
double rel(double a, double b) { return std::abs(a - b) / std::max(std::abs(b), 1e-30); }
double ch(Vec3 v, int c) { return c == 0 ? v.x : c == 1 ? v.y : v.z; }
}  // namespace

TEST_CASE("transmittance LUT: exact at the texel centres, bilinear in between within 1 %") {
  for (const char* name : {"earth", "titan"}) {
    const Params p = for_body(name);
    const double R = std::string_view(name) == "earth" ? 6.371e6 : 2.5755e6;
    const Luts L = make_luts(p, R);
    std::mt19937 rng(3);
    std::uniform_real_distribution<double> U(0, 1);
    double worst = 0;
    int n = 0;
    for (int i = 0; i < 400; ++i) {
      const double r = R + U(rng) * p.top, mu_h = -std::sqrt(std::max(0.0, 1 - R * R / (r * r)));
      const double mu = mu_h + (1 - mu_h) * U(rng);
      Vec3 tau;
      if (!optical_depth(p, R, {0, 0, r}, {std::sqrt(1 - mu * mu), 0, mu}, 2048, tau)) continue;
      const Vec3 want{std::exp(-tau.x), std::exp(-tau.y), std::exp(-tau.z)};
      const Vec3 got = lut_transmittance(L, r, mu);
      for (int c = 0; c < 3; ++c) if (ch(want, c) > 0.01) { worst = std::max(worst, rel(ch(got, c), ch(want, c))); ++n; }
    }
    MESSAGE(name << ": " << n << " values, worst relative " << worst);
    CHECK(n > 600);
    CHECK(worst < 0.01);
  }
}

TEST_CASE("LUT single scattering equals the nested-ray single scattering") {
  const Params p = for_body("earth");
  const double R = 6.371e6;
  const Luts L = make_luts(p, R);
  for (const View& v : {nadir(R, p.top), limb(R, p.top, 5e3), limb(R, p.top, 30e3)}) {
    const Vec3 sun = sun_at_zenith_angle(40);
    const Result a = integrate(p, R, v.cam, v.d, v.t0, v.t1, sun, 1.0, 2048, 64);  // its attenuation to the end of each step is biased by 2 % at N = 256 (5 km limb)
    const Result b = integrate_lut(p, L, v.cam, v.d, v.t0, v.t1, sun, 1.0, 256, false, v.ground);
    for (int c = 0; c < 3; ++c) {
      CHECK(rel(ch(b.inscatter, c), ch(a.inscatter, c)) < 0.02);
      CHECK(rel(ch(b.transmittance, c), ch(a.transmittance, c)) < 1e-3);
    }
  }
}

TEST_CASE("Earth: LUT multiple scattering vs a Monte Carlo of every order (5 %, 10 % at a low sun), with the renderer's 16 steps") {
  struct Case { const char* body; double R; int kind; double h, sun_deg, tol; };  // kind 0 nadir, 1 limb at tangent height h
  const Case cases[] = {{"earth", 6.371e6, 0, 0, 40, 0.05}, {"earth", 6.371e6, 0, 0, 80, 0.10}, {"earth", 6.371e6, 1, 10e3, 0, 0.05},
                        {"earth", 6.371e6, 1, 30e3, 0, 0.05}};
  for (const Case& k : cases) {
    const Params p = for_body(k.body);
    const Luts L = make_luts(p, k.R);
    const View v = k.kind == 0 ? nadir(k.R, p.top) : limb(k.R, p.top, k.h);
    const Vec3 sun = sun_at_zenith_angle(k.sun_deg);
    const mc::Estimate ref = mc::radiance(p, k.R, v.cam, v.d, sun, 20000);
    const Result ms = integrate_lut(p, L, v.cam, v.d, v.t0, v.t1, sun, 1.0, 16, true, v.ground);
    const Result ss = integrate_lut(p, L, v.cam, v.d, v.t0, v.t1, sun, 1.0, 16, false, v.ground);
    for (int c = 0; c < 3; ++c) {
      const double m = ch(ref.mean, c), s = ch(ref.sigma, c);
      MESSAGE(std::string(k.body) << (k.kind ? " limb " : " nadir ") << k.h / 1e3 << " km, sun " << k.sun_deg << " deg, ch " << c << ": MC " << m << " +- " << s << ", LUT " << ch(ms.inscatter, c)
                     << " (single only " << ch(ss.inscatter, c) << ")");
      CHECK(std::abs(ch(ms.inscatter, c) - m) <= k.tol * m + 3 * s);
    }
  }
}

namespace {
// Total radiance at the disc centre (nadir, the Sun at `zen`): the ground seen through the haze plus the in-scatter, against the Monte Carlo's
// in-scatter plus the same ground term. The ground term is the renderer's (true transmittances), so the comparison is what the screen shows.
struct Total { Vec3 model, mc; };
Total nadir_total(const Params& p, double R, double zen, int paths) {
  const View v = nadir(R, p.top);
  const Vec3 sun = sun_at_zenith_angle(zen);
  const Luts L = make_luts(p, R);
  const Result r = integrate_lut(p, L, v.cam, v.d, v.t0, v.t1, sun, 1.0, 16, true, true);
  const double mu0 = std::cos(zen * M_PI / 180);
  const Vec3 surf = mu0 * vmul(p.ground_albedo, vmul(lut_transmittance(L, R, mu0), r.transmittance));
  return {surf + r.inscatter, surf + mc::radiance(p, R, v.cam, v.d, sun, paths).mean};
}
double worst_rel(const Total& t) {
  double w = 0;
  for (int c = 0; c < 3; ++c) w = std::max(w, rel(ch(t.model, c), ch(t.mc, c)));
  return w;
}
}  // namespace

TEST_CASE("Mars dust, Titan and Venus hazes: total radiance at the disc centre against a Monte Carlo of every order") {
  // Hillaire's isotropic multiple scattering fails for forward-scattering dust and thick hazes (Mars plain: 3x the Monte Carlo's diffuse light
  // over a black ground); each body uses the build that the Monte Carlo prefers (atmosphere::for_body). Measured with the renderer's 16 view
  // steps (2026-12-19, worst channel): Mars -14.5 % (sun 0 deg), Titan +7 % (40 deg) and +18 % (70 deg), Venus -7.5 % (70 deg). Tolerance 15 %,
  // 20 % at 70 deg; set after the measurement, so the mutation below carries the weight: the other build misses by 39-45 % and must fail.
  struct B { const char* name; double R; int paths; };
  for (const B& b : {B{"mars", 3.3895e6, 20000}, B{"titan", 2.5755e6, 4000}, B{"venus", 6.0518e6, 4000}}) {
    const Params p = for_body(b.name);
    double other_worst = 0;
    for (double zen : {0.0, 40.0, 70.0}) {
      const Total t = nadir_total(p, b.R, zen, b.paths);
      MESSAGE(std::string(b.name) << " sun " << zen << " deg: model/MC " << ch(t.model, 0) / ch(t.mc, 0) << " " << ch(t.model, 1) / ch(t.mc, 1) << " " << ch(t.model, 2) / ch(t.mc, 2));
      CHECK(worst_rel(t) < (zen > 60 ? 0.20 : 0.15));
      Params q = p;
      q.similarity = !p.similarity;
      other_worst = std::max(other_worst, worst_rel(nadir_total(q, b.R, zen, b.paths)));
    }
    MESSAGE(std::string(b.name) << ": the other build's worst " << other_worst);
    CHECK(other_worst > 0.20);
  }
}

TEST_CASE("Titan and Venus: the disc's geometric albedo against the published one") {
  // Replaces the v2 single-scattering colour check (the haze was tuned with one scattering order and came out R/B 16 with all of them).
  // Titan: absolute, Karkoschka 1994 full-disc albedo, 600-700 / 500-600 / 400-500 nm means. Venus: colour ratios of Mallama et al. 2017 Table 7
  // (R, V, B) fitted, and its absolute level (not fitted, 0.953 of the published one) within 6 %.
  {
    const Params p = for_body("titan");
    const double R = 2575.5e3;
    const Vec3 g = geometric_albedo(p, make_luts(p, R), 0.27);
    MESSAGE("Titan p = " << g.x << " " << g.y << " " << g.z << " (Karkoschka 0.2735 0.2198 0.1295)");
    CHECK(rel(g.x, 0.2735) < 0.02);
    CHECK(rel(g.y, 0.2198) < 0.02);
    CHECK(rel(g.z, 0.1295) < 0.02);
    Params grey = p;  // mutation: no absorption must not pass for Titan's colour
    grey.beta_abs = {0, 0, 0};
    const Vec3 gg = geometric_albedo(grey, make_luts(grey, R), 0.27, 100);
    CHECK_FALSE(gg.x / gg.z > 1.5);
  }
  {
    const Params p = for_body("venus");
    const Vec3 g = geometric_albedo(p, make_luts(p, 6051.8e3), 1.0);
    MESSAGE("Venus p = " << g.x << " " << g.y << " " << g.z << " (Mallama R 0.708 V 0.689 B 0.658)");
    CHECK(rel(g.y / g.x, 0.689 / 0.708) < 0.02);
    CHECK(rel(g.z / g.x, 0.658 / 0.708) < 0.02);
    CHECK(rel(g.y, 0.689) < 0.06);  // the level is not fitted: measured 0.953 of it
  }
}
