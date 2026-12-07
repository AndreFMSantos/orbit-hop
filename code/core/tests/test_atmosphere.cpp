// Atmosphere oracles: the optical depth integrator against the closed form, the blue sky and red sunset, the limb glow scale, energy sanity.
#include <cmath>
#include <doctest/doctest.h>

#include "ohop/atmosphere.hpp"

using namespace ohop;
using namespace ohop::atmosphere;

TEST_CASE("vertical Rayleigh optical depth: integrator vs beta H (1 - exp(-top/H))") {
  const Params p = for_body("earth");
  const double R = 6.371e6;
  Vec3 tau;
  REQUIRE(optical_depth(p, R, {0, 0, R}, {0, 0, 1}, 256, tau));
  const double expect_rayleigh_g = p.beta_rayleigh.y * p.H_rayleigh * (1 - std::exp(-p.top / p.H_rayleigh));
  const double expect_mie = p.beta_mie.y * p.H_mie * (1 - std::exp(-p.top / p.H_mie));
  CHECK(tau.y == doctest::Approx(expect_rayleigh_g + expect_mie).epsilon(2e-3));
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


TEST_CASE("Titan: an orange haze that dims the surface, not a grey one that lets the blue through") {
  // Nadir view of a Lambert surface (albedo 0.27, sun overhead) through the whole haze, as the renderer composes it: surface * transmittance + in-scatter.
  const double R = 2.5755e6;
  auto view = [&](Params p, Vec3& colour, Vec3& trans) {
    const Vec3 sun{0, 0, 1};
    const Result r = integrate(p, R, {0, 0, R + p.top}, {0, 0, -1}, 0, p.top, sun, 1.0, 64, 16);
    const double s = 0.27;  // surface radiance for E = 1: albedo * cos, spectrally flat
    colour = Vec3{s * r.transmittance.x + r.inscatter.x, s * r.transmittance.y + r.inscatter.y, s * r.transmittance.z + r.inscatter.z};
    trans = r.transmittance;
  };
  Vec3 col, tr;
  const Params titan = for_body("titan");
  view(titan, col, tr);
  CHECK(col.x > col.y);
  CHECK(col.y > col.z);
  CHECK(col.x / col.z > 2.0);   // orange-brown
  CHECK(tr.x < 0.1);            // the surface (938 nm-like map) reaches the camera at only a few percent
  CHECK(tr.z <= tr.x);          // no blue bias in what is left of the surface: that was the blue blotch
  // mutation: the same haze without absorption (what the model had) must fail those criteria
  Params grey = titan;
  grey.beta_abs = {0, 0, 0};
  Vec3 gcol, gtr;
  view(grey, gcol, gtr);
  CHECK_FALSE((gcol.x / gcol.z > 2.0 && gtr.z <= gtr.x));
}
