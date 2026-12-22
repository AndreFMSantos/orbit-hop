// v3 block 6: the analytic spacecraft models (core/include/ohop/craft.hpp). Published sizes, attitude rules, the ray casting against a
// brute-force march, and the view factor of the planet's light against a direct integral.
#include <cmath>
#include <doctest/doctest.h>
#include <random>
#include <string>

#include "ohop/craft.hpp"

using namespace ohop;
using craft::Kind;
using craft::Part;

namespace {

// the support function of a part (the largest u . x over its points; exact for the convex hull)
double support(const Part& p, Vec3 u) {
  if (p.kind == Kind::Prism) {
    const double k = 1.0 / std::cos(M_PI / p.sides);
    double best = -1e300;
    for (int j = 0; j < p.sides; ++j) {
      const double a = 2 * M_PI * j / p.sides + M_PI / p.sides;  // the corners, between the side normals
      for (const double z : {-1.0, 1.0}) {
        const Vec3 v = p.centre + (k * std::cos(a) * p.half.x) * p.ex + (k * std::sin(a) * p.half.y) * p.ey + (z * p.half.z) * p.ez;
        best = std::max(best, dot(u, v));
      }
    }
    return best;
  }
  const double rim = std::hypot(p.half.x * dot(p.ex, u), p.half.y * dot(p.ey, u));
  if (p.kind == Kind::Cylinder) return dot(p.centre, u) + p.half.z * std::abs(dot(p.ez, u)) + rim;
  return std::max(dot(p.centre, u), dot(p.centre, u) + p.half.z * dot(p.ez, u) + rim);  // dish: the vertex or the rim
}
double extent(const std::vector<Part>& parts, Vec3 u, std::vector<int> only = {}) {
  if (only.empty())
    for (size_t k = 0; k < parts.size(); ++k) only.push_back(int(k));
  double hi = -1e300, lo = -1e300;
  for (const int k : only) {
    hi = std::max(hi, support(parts[size_t(k)], u));
    lo = std::max(lo, support(parts[size_t(k)], -1.0 * u));
  }
  return hi + lo;
}

// is the scaled-frame point q inside the part's solid (prism, cylinder)?
bool inside_scaled(const Part& p, Vec3 q) {
  if (std::abs(q.z) > 1) return false;
  if (p.kind == Kind::Cylinder) return q.x * q.x + q.y * q.y <= 1;
  for (int j = 0; j < p.sides; ++j) {
    const double a = 2 * M_PI * j / p.sides;
    if (std::cos(a) * q.x + std::sin(a) * q.y > 1) return false;
  }
  return true;
}
Vec3 to_scaled(const Part& p, Vec3 x) {
  const Vec3 r = x - p.centre;
  return {dot(r, p.ex) / p.half.x, dot(r, p.ey) / p.half.y, dot(r, p.ez) / p.half.z};
}
double dish_f(const Part& p, Vec3 x) {
  const Vec3 q = to_scaled(p, x);
  return q.x * q.x + q.y * q.y - q.z;
}

// the first t > 0 at which the ray enters the solid / crosses the dish, by marching in small steps and bisecting
double march(const Part& p, Vec3 o, Vec3 d, double tmax, int steps) {
  const double dt = tmax / steps;
  if (p.kind == Kind::Dish) {
    double fa = dish_f(p, o);
    for (int i = 1; i <= steps; ++i) {
      const double tb = i * dt, fb = dish_f(p, o + tb * d);
      if ((fa < 0) != (fb < 0)) {
        double a = tb - dt, b = tb;
        for (int k = 0; k < 100; ++k) {
          const double m = 0.5 * (a + b);
          if ((dish_f(p, o + a * d) < 0) != (dish_f(p, o + m * d) < 0)) b = m;
          else a = m;
        }
        const double z = to_scaled(p, o + a * d).z;
        if (z >= 0 && z <= 1) return a;
      }
      fa = fb;
    }
    return -1;
  }
  for (int i = 1; i <= steps; ++i) {
    if (!inside_scaled(p, to_scaled(p, o + i * dt * d))) continue;
    double a = (i - 1) * dt, b = i * dt;
    for (int k = 0; k < 100; ++k) {
      const double m = 0.5 * (a + b);
      if (inside_scaled(p, to_scaled(p, o + m * d))) b = m;
      else a = m;
    }
    return b;
  }
  return -1;
}

Vec3 random_unit(std::mt19937_64& g) {
  std::normal_distribution<double> n;
  return normalize(Vec3{n(g), n(g), n(g)});
}

}  // namespace

TEST_CASE("craft models have the published sizes") {
  // ISS, arrays facing a Sun along x (so their width lies along the truss)
  const craft::Model* iss = craft::model("iss");
  REQUIRE(iss);
  const auto ip = craft::pose(*iss, {1, 0, 0});
  CHECK(extent(ip, {0, 1, 0}) == doctest::Approx(109.0).epsilon(0.01));  // NASA: wingspan 356 ft (109 m)
  CHECK(extent(ip, {0, 1, 0}, {0}) == doctest::Approx(94.0).epsilon(0.01));  // NASA: truss length 310 ft (94 m)
  CHECK(extent(ip, {0, 0, 1}, {1, 2}) == doctest::Approx(73.0).epsilon(0.005));  // NASA: 239 ft across both longitudinally aligned arrays (73 m)

  const craft::Model* hst = craft::model("hubble");
  REQUIRE(hst);
  const auto hp = craft::pose(*hst, {-1, 0, 0});
  CHECK(extent(hp, {0, 0, 1}, {0, 1}) == doctest::Approx(13.2).epsilon(0.01));  // NASA: 43.5 ft (13.2 m)
  CHECK(extent(hp, {1, 0, 0}, {0}) == doctest::Approx(4.2).epsilon(0.01));      // ESA: 4.2 m
  CHECK(2 * hp[3].half.x == doctest::Approx(2.45));                              // ESA: each array 2.45 m x 7.56 m
  CHECK(2 * hp[3].half.y == doctest::Approx(7.56));

  const craft::Model* vgr = craft::model("voyager1");
  REQUIRE(vgr);
  REQUIRE(craft::model("voyager2") == vgr);
  const auto vp = craft::pose(*vgr, {0, 0, 1});
  CHECK(extent(vp, {1, 0, 0}, {1}) == doctest::Approx(3.66).epsilon(0.02));      // JPL: 3.7 m high-gain antenna
  CHECK(extent(vp, {0, 1, 0}, {0}) >= 1.78);                                     // the ten-sided bus, 1.78 m across the flats
  const Part& boom = vp.back();
  CHECK(2 * boom.half.z == doctest::Approx(13.0).epsilon(1e-9));                 // JPL: 13 m magnetometer boom

  const craft::Model* nh = craft::model("newhorizons");
  REQUIRE(nh);
  const auto np = craft::pose(*nh, {0, 0, 1});
  CHECK(extent(np, {0, 1, 0}, {1}) == doctest::Approx(2.1).epsilon(0.01));      // JHU APL: 2.1 m dish

  const craft::Model* psp = craft::model("parker");
  REQUIRE(psp);
  const auto pp = craft::pose(*psp, {0, 0, 1});
  CHECK(extent(pp, {1, 0, 0}, {0}) == doctest::Approx(2.4).epsilon(0.01));       // NASA: 8 ft (2.4 m) shield
  CHECK(2 * pp[0].half.z == doctest::Approx(0.1143).epsilon(1e-9));              // NASA: 4.5 in (11.43 cm)
  CHECK(extent(pp, {0, 0, 1}) == doctest::Approx(3.0).epsilon(0.05));            // NASA: about 9.8 ft (3 m) tall

  const craft::Model* jw = craft::model("jwst");
  REQUIRE(jw);
  const auto jp = craft::pose(*jw, {0, 0, 1});
  CHECK(extent(jp, {1, 0, 0}, {0}) == doctest::Approx(21.197).epsilon(1e-4));    // sunshield 21.197 m x 14.162 m
  CHECK(extent(jp, {0, 1, 0}, {0}) == doctest::Approx(14.162).epsilon(1e-4));
  std::vector<int> segs;
  for (size_t k = 0; k < jp.size(); ++k)
    if (jp[k].mat == craft::kMirrorGold && jp[k].kind == Kind::Prism) segs.push_back(int(k));
  CHECK(segs.size() == 18);  // NASA: 18 hexagonal segments, 1.32 m flat to flat
  for (const int k : segs) CHECK(2 * jp[size_t(k)].half.x == doctest::Approx(1.32));
  const double across = extent(jp, {0, 1, 0}, segs);
  CHECK(across >= 6.5);  // NASA gives the primary as 6.5 m (and 6.6 m on another page)
  CHECK(across <= 6.7);
  // no two segments overlap: their centres are at least one flat-to-flat width apart
  for (size_t a = 0; a < segs.size(); ++a)
    for (size_t b = a + 1; b < segs.size(); ++b) CHECK(norm(jp[size_t(segs[a])].centre - jp[size_t(segs[b])].centre) >= 1.32);
}

TEST_CASE("craft bounding spheres hold every part in every pose") {
  std::mt19937_64 g(7);
  for (const char* key : {"iss", "hubble", "voyager1", "newhorizons", "parker", "jwst"}) {
    const craft::Model* m = craft::model(key);
    REQUIRE(m);
    CHECK(m->bound > 0);
    double worst = 0;
    for (int trial = 0; trial < 20; ++trial) {
      const auto parts = craft::pose(*m, random_unit(g));
      for (int k = 0; k < 200; ++k) {
        const Vec3 u = random_unit(g);
        for (const Part& p : parts) worst = std::max(worst, support(p, u));
      }
    }
    INFO(std::string(key) << ": furthest point " << worst << " m, bound " << m->bound << " m");
    MESSAGE(std::string(key) << ": bound " << m->bound << " m (furthest point seen " << worst << " m), close-up radius " << m->view_radius() << " m, " << m->parts.size() << " parts");
    CHECK(m->view_radius() <= m->bound);
    CHECK(worst <= m->bound);
    CHECK(worst >= 0.6 * m->bound);  // and not wildly loose (the shader culls with it)
  }
}

TEST_CASE("craft attitude rules") {
  craft::Context c;
  c.sun = {0, 0, 0};
  c.earth = {1.2e11, -8.0e10, 3.0e10};
  c.earth_v = {1.5e4, 2.2e4, 9.0e3};
  auto ortho = [](const craft::Axes& a) {
    CHECK(norm(a.x) == doctest::Approx(1).epsilon(1e-12));
    CHECK(norm(a.y) == doctest::Approx(1).epsilon(1e-12));
    CHECK(norm(a.z) == doctest::Approx(1).epsilon(1e-12));
    CHECK(std::abs(dot(a.x, a.y)) < 1e-12);
    CHECK(std::abs(dot(a.x, a.z)) < 1e-12);
    CHECK(dot(cross(a.x, a.y), a.z) == doctest::Approx(1).epsilon(1e-12));
  };
  // a LEO craft: 6.8e3 km from the Earth, circular speed, inclined orbit
  const Vec3 rr{4.0e6, 5.0e6, 2.2e6};
  const Vec3 hh = normalize(cross(rr, Vec3{0.3, -0.2, 1.0}));
  const Vec3 vv = std::sqrt(3.986004418e14 / norm(rr)) * normalize(cross(hh, rr));
  c.r = c.earth + rr;
  c.v = c.earth_v + vv;
  {
    const craft::Axes a = craft::attitude("iss", c);
    ortho(a);
    CHECK(dot(a.z, normalize(rr)) == doctest::Approx(-1).epsilon(1e-12));  // z to nadir
    CHECK(dot(a.x, normalize(vv)) == doctest::Approx(1).epsilon(1e-12));   // x along the velocity (circular orbit)
    CHECK(dot(a.y, hh) == doctest::Approx(-1).epsilon(1e-12));             // y = minus the orbit normal
  }
  {
    const craft::Axes a = craft::attitude("hubble", c);
    ortho(a);
    const Vec3 s = normalize(c.sun - c.r), zen = normalize(rr);
    CHECK(std::abs(dot(a.z, s)) < 1e-12);                                   // the aperture perpendicular to the Sun
    CHECK(dot(a.x, s) == doctest::Approx(-1).epsilon(1e-12));              // the Sun on the -V3 side, in the V1-V3 plane
    CHECK(dot(a.z, zen) == doctest::Approx(std::sqrt(1 - dot(zen, s) * dot(zen, s))).epsilon(1e-12));  // as near the zenith as allowed
    craft::Context overhead = c;  // the Sun at the zenith: still a valid frame
    overhead.r = c.earth - norm(rr) * normalize(c.earth - c.sun);
    const craft::Axes b = craft::attitude("hubble", overhead);
    ortho(b);
  }
  c.r = {3.0e12, -1.4e13, 8.0e12};  // deep space
  c.v = {1.0e4, -3.0e4, 1.5e4};
  for (const char* key : {"voyager1", "voyager2", "newhorizons"}) {
    const craft::Axes a = craft::attitude(key, c);
    ortho(a);
    CHECK(dot(a.z, normalize(c.earth - c.r)) == doctest::Approx(1).epsilon(1e-12));  // the dish to the Earth
    const Vec3 can = craft::canopus();
    const Vec3 cp = normalize(can - dot(can, a.z) * a.z);
    CHECK(dot(a.x, cp) == doctest::Approx(1).epsilon(1e-12));                        // roll on Canopus
  }
  for (const char* key : {"parker", "jwst"}) {
    const craft::Axes a = craft::attitude(key, c);
    ortho(a);
    CHECK(dot(a.z, normalize(c.sun - c.r)) == doctest::Approx(1).epsilon(1e-12));    // shield to the Sun
    const Vec3 n = craft::ecliptic_north();
    CHECK(dot(a.x, normalize(n - dot(n, a.z) * a.z)) == doctest::Approx(1).epsilon(1e-12));  // JWST: boresight to the north ecliptic pole
  }
  CHECK(norm(craft::ecliptic_north()) == doctest::Approx(1));
  CHECK(craft::canopus().z == doctest::Approx(std::sin(-(52 + 41 / 60.0 + 44 / 3600.0) * M_PI / 180)));
}

TEST_CASE("craft solar arrays face the Sun") {
  std::mt19937_64 g(11);
  const craft::Model* iss = craft::model("iss");
  const craft::Model* hst = craft::model("hubble");
  for (int trial = 0; trial < 200; ++trial) {
    const Vec3 s = random_unit(g);
    if (std::abs(s.y) > 0.999) continue;
    const auto ip = craft::pose(*iss, s);
    for (size_t k = 0; k < ip.size(); ++k) {
      const Part& p = ip[k], &raw = iss->parts[k];
      if (p.track == craft::Track::SunTwoAxis) {
        CHECK(dot(p.ez, s) == doctest::Approx(1).epsilon(1e-12));   // two joints: square on to the Sun
        CHECK(std::abs(dot(p.ey, p.hinge)) < 1e-12);               // the long axis stays perpendicular to the truss
        CHECK(norm(p.centre - (raw.centre + raw.reach * p.ey)) < 1e-9);
      } else if (p.track == craft::Track::SunAboutHinge) {
        const Vec3 sp = s - dot(s, p.hinge) * p.hinge;
        CHECK(dot(p.ez, normalize(sp)) == doctest::Approx(1).epsilon(1e-12));  // one joint: as square on as it allows
        CHECK(dot(p.ey, p.hinge) == doctest::Approx(1).epsilon(1e-12));
      }
      CHECK(dot(cross(p.ex, p.ey), p.ez) == doctest::Approx(1).epsilon(1e-12));
    }
    // Hubble's attitude puts the Sun at -V3 (x), so its arrays (hinge V2) face it exactly
    const auto hp = craft::pose(*hst, {-1, 0, 0});
    for (const Part& p : hp)
      if (p.track != craft::Track::Fixed) CHECK(dot(p.ez, {-1, 0, 0}) == doctest::Approx(1).epsilon(1e-12));
  }
}

TEST_CASE("craft ray casting matches a brute-force march") {
  std::mt19937_64 g(3);
  std::uniform_real_distribution<double> U(0.2, 3.0);
  int hits = 0, misses = 0;
  for (int trial = 0; trial < 600; ++trial) {
    const int kind = trial % 3;
    const int sides = kind == 0 ? 3 + (trial / 3) % 8 : 4;
    const Vec3 ax = random_unit(g);
    Part p = craft::detail::oriented(Kind(kind), {U(g) - 1.5, U(g) - 1.5, U(g) - 1.5}, ax, random_unit(g),
                                     {U(g), kind == 2 ? 0 : U(g), U(g)}, craft::kWhite, sides);
    if (kind == 2) p.half.y = p.half.x;
    const Vec3 o = p.centre + 12.0 * random_unit(g);
    const Vec3 d = normalize(p.centre + Vec3{U(g) - 1.6, U(g) - 1.6, U(g) - 1.6} - o);
    double t;
    Vec3 n;
    const bool h = craft::hit(p, o, d, 0.0, t, n);
    const double want = march(p, o, d, 30.0, 30000);
    INFO("trial " << trial << " kind " << kind << " sides " << sides);
    CHECK(h == (want > 0));
    if (!h || want <= 0) { ++misses; continue; }
    ++hits;
    CHECK(t == doctest::Approx(want).epsilon(1e-9));
    CHECK(norm(n) == doctest::Approx(1).epsilon(1e-12));
    CHECK(dot(n, d) < 0);  // faces the ray
    const Vec3 P = o + t * d;
    if (kind == 2) {
      CHECK((dish_f(p, P + 1e-6 * n) < 0) != (dish_f(p, P - 1e-6 * n) < 0));  // across the surface
    } else {
      CHECK(!inside_scaled(p, to_scaled(p, P + 1e-6 * n)));  // just outside along the normal, just inside against it
      CHECK(inside_scaled(p, to_scaled(p, P - 1e-6 * n)));
    }
  }
  INFO(hits << " hits, " << misses << " misses");
  CHECK(hits > 200);
  CHECK(misses > 50);
  // a ray from inside a solid does not hit it; the dish is a shell, hit from inside its bowl
  const Part b = craft::detail::box({0, 0, 0}, {1, 1, 1}, craft::kWhite);
  double t;
  Vec3 n;
  CHECK(!craft::hit(b, {0, 0, 0}, {1, 0, 0}, 0.0, t, n));
  const Part dsh = craft::detail::dish({0, 0, 0}, {0, 0, 1}, 1.0, 0.5, craft::kWhite);
  REQUIRE(craft::hit(dsh, {0, 0, 0.3}, {0, 0, -1}, 0.0, t, n));
  CHECK(t == doctest::Approx(0.3));
  CHECK(n.z == doctest::Approx(1));
}

TEST_CASE("craft shading: shadows between parts and inside a dish") {
  std::vector<Part> parts = {craft::detail::box({0, 0, 0}, {1, 1, 0.1}, craft::kWhite), craft::detail::box({0, 0, 3}, {0.5, 0.5, 0.1}, craft::kWhite)};
  craft::Light L;
  L.sun = {0, 0, 1};
  L.sun_irr = 1;
  const Vec3 d{0, 0, -1};
  const Vec3 lit = craft::radiance(parts, 0, {0.9, 0.9, 0.1}, {0, 0, 1}, d, L);
  const Vec3 dark = craft::radiance(parts, 0, {0, 0, 0.1}, {0, 0, 1}, d, L);
  CHECK(lit.x > 0.8);
  CHECK(dark.x == 0);
  CHECK(craft::radiance(parts, 0, {0, 0, 0.1}, {0, 0, 1}, d, L, false).x == doctest::Approx(lit.x));
  // a deep dish lit from low on its +x side (17 deg up): the light comes in over the +x rim and reaches only the upper part of the -x wall.
  // At x = -0.5 (z = 0.25) the wall faces the Sun but the way out meets the +x wall at x = 0.8, z = 0.64; at x = -0.9 (z = 0.81) it clears the rim.
  const std::vector<Part> dish = {craft::detail::dish({0, 0, 0}, {0, 0, 1}, 1.0, 1.0, craft::kWhite)};
  L.sun = normalize(Vec3{1, 0, 0.3});
  double t;
  Vec3 n;
  REQUIRE(craft::hit(dish[0], {-0.5, 0, 5}, {0, 0, -1}, 0.0, t, n));
  CHECK(dot(n, L.sun) > 0);
  CHECK(craft::radiance(dish, 0, Vec3{-0.5, 0, 5} + t * Vec3{0, 0, -1}, n, {0, 0, -1}, L).x == 0);
  REQUIRE(craft::hit(dish[0], {-0.9, 0, 5}, {0, 0, -1}, 0.0, t, n));
  CHECK(craft::radiance(dish, 0, Vec3{-0.9, 0, 5} + t * Vec3{0, 0, -1}, n, {0, 0, -1}, L).x > 0.1);
}

TEST_CASE("planet light: the view factor of a tilted surface to a sphere") {
  // direct integral over the sphere's disc: F = (1/pi) int max(n . w, 0) dOmega; the azimuth done exactly, the polar angle by Simpson's rule
  auto direct = [](double theta, double rho) {
    const int N = 20000;
    double sum = 0;
    for (int i = 0; i <= N; ++i) {
      const double b = rho * i / N;
      const double A = std::cos(theta) * std::cos(b), B = std::sin(theta) * std::sin(b);
      double I;
      if (A >= B) I = 2 * M_PI * A;
      else if (A <= -B) I = 0;
      else { const double f0 = std::acos(-A / B); I = 2 * (A * f0 + B * std::sin(f0)); }
      const double w = (i == 0 || i == N) ? 1 : (i % 2 ? 4 : 2);
      sum += w * I * std::sin(b);
    }
    return sum * (rho / N) / 3 / M_PI;
  };
  double worst = 0;
  for (const double rho_deg : {2.0, 20.0, 45.0, 70.0, 85.0})
    for (int k = 0; k <= 36; ++k) {
      const double theta = M_PI * k / 36, rho = rho_deg * M_PI / 180;
      const double want = direct(theta, rho), got = craft::sphere_view_factor(std::cos(theta), std::sin(rho));
      worst = std::max(worst, std::abs(got - want));
      INFO("rho " << rho_deg << " deg, theta " << 5 * k << " deg: " << got << " vs " << want);
      CHECK(std::abs(got - want) < 1e-6);
    }
  MESSAGE("view factor: worst difference from the direct integral " << worst);
  // the ISS at 420 km facing nadir: the Earth fills sin^2 rho of the hemisphere
  const double s = 6371.0 / 6791.0;
  CHECK(craft::sphere_view_factor(1.0, s) == doctest::Approx(s * s));
  // the mean radiance of a Lambert disc: 2/3 A E at full phase, 0 at new
  CHECK(craft::lambert_disc_radiance(0.3, 1.0, 1.0) == doctest::Approx(0.2));
  CHECK(craft::lambert_disc_radiance(0.3, 1.0, -1.0) == doctest::Approx(0.0).epsilon(1e-12));
}
