// Eclipse overlap against numerical integration over the Sun's disc; the umbra length formula; ring boundaries and the single-scattering limits.
#include <cmath>
#include <doctest/doctest.h>
#include <random>

#include "ohop/eclipse.hpp"
#include "ohop/rings.hpp"

using namespace ohop;

TEST_CASE("disc overlap area equals brute-force integration, all regimes") {
  std::mt19937 g(1);
  std::uniform_real_distribution<double> u(0.2, 2.0), v(0.0, 3.0);
  for (int k = 0; k < 40; ++k) {
    const double a = u(g), b = u(g), d = v(g);
    // integrate over a grid on the disc of radius a
    const int N = 1500;
    double area = 0;
    const double h = 2 * a / N;
    for (int i = 0; i < N; ++i)
      for (int j = 0; j < N; ++j) {
        const double x = -a + (i + 0.5) * h, y = -a + (j + 0.5) * h;
        if (x * x + y * y <= a * a && (x - d) * (x - d) + y * y <= b * b) area += h * h;
      }
    CHECK(std::abs(eclipse::overlap_area(a, b, d) - area) < 4e-3 * M_PI * a * a);
  }
}

TEST_CASE("a huge occluder (a planet seen from its ring): the straight-edge form equals brute force where the lens formula would cancel") {
  const double a = 0.0047;                                         // the Sun
  for (const double b : {0.3, 0.6, 1.2}) {
    for (const double f : {-0.9, -0.4, 0.0, 0.5, 0.95}) {          // the occluder's edge sits f * a from the Sun's centre (negative: covering the centre)
      const double d = b + f * a;
      const int N = 800;
      double area = 0;
      const double h = 2 * a / N;
      for (int i = 0; i < N; ++i)
        for (int j = 0; j < N; ++j) {
          const double x = -a + (i + 0.5) * h, y = -a + (j + 0.5) * h;
          if (x * x + y * y <= a * a && (x - d) * (x - d) + y * y <= b * b) area += h * h;
        }
      CHECK(std::abs(eclipse::overlap_area(a, b, d) - area) < 3e-3 * M_PI * a * a);
    }
  }
}

TEST_CASE("visible fraction: full, partial, total and annular limits") {
  CHECK(eclipse::visible_fraction(0.0047, 0.0047, 0.02) == 1.0);
  CHECK(eclipse::visible_fraction(0.0047, 0.0048, 0.0) == 0.0);                 // total: occluder larger
  CHECK(eclipse::visible_fraction(0.0047, 0.0045, 0.0) == doctest::Approx(1 - (0.0045 / 0.0047) * (0.0045 / 0.0047)));  // annular: ring of Sun left
  const double half = eclipse::visible_fraction(0.01, 0.01, 0.01);
  CHECK(half > 0.3); CHECK(half < 0.7);
}

TEST_CASE("the Moon's umbra: length from similar triangles, and it reaches Earth only when the Moon is near perigee") {
  const double Rs = 6.957e8, Rm = 1.7374e6, Dsun = 1.496e11;
  auto umbra_length = [&](double dsm) { return Rm * (dsm) / (Rs - Rm); };  // from the Moon, along the axis, for a Sun at distance dsm from the Moon
  const double L = umbra_length(Dsun);
  CHECK(L / 1e3 == doctest::Approx(373300).epsilon(0.01));       // ~ 373,000 km (published 3.7e5 km)
  CHECK(L > 3.56e8);                                             // reaches the Earth (3.56e8 m) at perigee ...
  CHECK(L < 4.06e8);                                             // ... but the umbra tip is short of the apogee distance
  // sun_visibility through a point on the axis at the tip: fraction -> 1 beyond the tip, 0 well inside the umbra
  const Vec3 sun_dir{1, 0, 0};
  const double alpha_s = std::asin(Rs / Dsun);
  const double x_inside = 0.5 * L;     // half way along the umbra
  CHECK(eclipse::sun_visibility({-x_inside, 0, 0}, sun_dir, alpha_s, {0, 0, 0}, Rm) == 0.0);  // the occluder is at the origin, the point on the shadow side: but sun_dir points to +x => the Moon is toward the Sun
  CHECK(eclipse::sun_visibility({x_inside, 0, 0}, sun_dir, alpha_s, {0, 0, 0}, Rm) == 1.0);   // a point on the sunward side
}

TEST_CASE("Saturn's ring boundaries and the optical depth profile") {
  using namespace rings;
  CHECK(tau(kSaturn, 60000) == 0);                    // inside the D ring
  CHECK(tau(kSaturn, 80000) > 0.08);                  // C
  CHECK(tau(kSaturn, 100000) > 1.0);                  // B is the densest
  CHECK(tau(kSaturn, 119500) < 0.2);                  // Cassini division
  CHECK(tau(kSaturn, 130000) > 0.4);                  // A
  CHECK(tau(kSaturn, 133580) < 0.05);                 // Encke gap
  CHECK(tau(kSaturn, 138000) == 0);                   // between A and F
  CHECK(tau(kSaturn, 140180) > 0.2);                  // F
  CHECK(tau(kSaturn, 145000) == 0);
  CHECK(tau(kUranus, 51149) >= 1.0);                  // epsilon
  CHECK(tau(kUranus, 49000) == 0);
  CHECK(tau(kNeptune, 62930) > 0.03);                 // Adams
}

TEST_CASE("ring radiance: thick slab = Lambert of albedo A, thin slab proportional to the column, directional albedo never exceeds A") {
  using namespace rings;
  CHECK(radiance(0.6, 1.0, 50.0, 0.6, 0.4, true) == doctest::Approx(0.6 * 0.6).epsilon(1e-9));  // A E mu_s
  const double thin = radiance(0.6, 1.0, 1e-4, 0.6, 0.4, true);
  CHECK(thin == doctest::Approx(0.6 * 0.6 * 1e-4 * (1 / 0.6 + 1 / 0.4)).epsilon(1e-3));
  CHECK(radiance(0.6, 1.0, 20.0, 0.6, 0.4, false) < 1e-6);     // a thick slab passes no light
  CHECK(radiance(0.6, 1.0, 1e-4, 0.6, 0.4, false) > 0);
  for (const double t : {0.01, 0.1, 1.0, 5.0})
    for (const double ms : {0.1, 0.5, 0.9}) {
      double dh = 0;                                           // directional-hemispherical albedo: integral of 2 L mu_v dmu_v / (E mu_s)
      const int N = 4000;
      for (int i = 0; i < N; ++i) { const double mv = (i + 0.5) / N; dh += 2 * radiance(0.6, 1.0, t, ms, mv, true) * mv / N / ms; }
      CHECK(dh <= 0.6 + 1e-6);
    }
  CHECK(radiance(0.5, 1.0, 1.0, 0.5, 0.50001, false) == doctest::Approx(radiance(0.5, 1.0, 1.0, 0.5, 0.5, false)).epsilon(1e-3));  // continuous at mu_s = mu_v
}
