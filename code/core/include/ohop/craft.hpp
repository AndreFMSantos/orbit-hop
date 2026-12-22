// Analytic 3D models of the spacecraft (v3 block 6): the ISS, Hubble, the Voyagers, New Horizons, Parker Solar Probe and JWST as a few dozen
// primitives (regular prisms, capped cylinders, paraboloid dishes), ray-cast like the planets, so aberration stays exact at any speed and the
// renderer stays mesh-free. Schematic, not engineering models: overall sizes follow the published figures (checked in tests/test_craft.cpp), the
// details are illustrative. Attitude rules follow how each craft is flown, where the app knows it (see attitude()).
//
// Frames: a model is built in its body frame (metres); attitude() gives the body axes in the ICRF; pose() turns the solar arrays to the Sun.
// The shader (shaders/scene.frag, craft section) mirrors hit() and radiance(); the GPU selftest compares the two pixel by pixel.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <string_view>
#include <vector>

#include "vec3.hpp"

namespace ohop::craft {

enum class Kind : int { Prism = 0, Cylinder = 1, Dish = 2 };
// Fixed: the part is rigid in the body frame. SunAboutHinge: the part turns about `hinge` (its long axis, local y) to face the Sun as far as one
// axis allows (Hubble, the Russian arrays). SunTwoAxis: two joints, so the part faces the Sun exactly; its long axis stays perpendicular to `hinge`
// (the ISS wings: the alpha joint turns about the truss, the beta gimbal about the wing's long axis).
enum class Track : int { Fixed = 0, SunAboutHinge = 1, SunTwoAxis = 2 };

// Schematic surface finishes: diffuse albedo (rgb), specular reflectance at normal incidence (rgb) and a Blinn-Phong exponent. Not measured BRDFs.
struct Material {
  Vec3 albedo, spec;
  double shininess = 16;
};
enum Mat : int { kWhite = 0, kGoldFoil, kSilverFoil, kCellAmber, kCellBlue, kBlack, kGrey, kMirrorGold, kSunshield, kAlumina, kCarbon, kMatCount };
inline const std::array<Material, kMatCount>& materials() {
  static const std::array<Material, kMatCount> m = {{
      {{0.80, 0.80, 0.78}, {0.03, 0.03, 0.03}, 16},   // white beta cloth / paint (ISS modules, radiators, Voyager's dish)
      {{0.62, 0.45, 0.16}, {0.15, 0.11, 0.04}, 24},   // gold-coloured multi-layer insulation
      {{0.60, 0.60, 0.62}, {0.25, 0.25, 0.25}, 32},   // aluminised insulation (Hubble)
      {{0.12, 0.08, 0.04}, {0.03, 0.03, 0.03}, 2000}, // the ISS arrays' amber cells under cover glass: a glint only within a few degrees of the mirror direction
      {{0.04, 0.06, 0.12}, {0.03, 0.03, 0.03}, 2000}, // blue silicon cells under cover glass
      {{0.07, 0.07, 0.07}, {0.02, 0.02, 0.02}, 8},    // black paint and blankets
      {{0.45, 0.45, 0.45}, {0.05, 0.05, 0.05}, 16},   // structure (truss, booms)
      {{0.06, 0.05, 0.02}, {0.90, 0.75, 0.30}, 256},  // gold-coated mirror
      {{0.55, 0.50, 0.62}, {0.30, 0.28, 0.32}, 32},   // JWST sunshield (aluminised Kapton, silicon-coated sun side)
      {{0.85, 0.85, 0.85}, {0.02, 0.02, 0.02}, 8},    // Parker's white alumina front face
      {{0.12, 0.12, 0.12}, {0.02, 0.02, 0.02}, 8},    // carbon-carbon
  }};
  return m;
}

struct Part {
  Kind kind = Kind::Prism;
  int sides = 4;  // prism: a regular polygon of apothem 1 in local x-y (side normals at 2 pi j / sides), scaled by half.x and half.y; 4 = a box
  Vec3 centre;    // body frame, m (tracked parts: the pivot)
  Vec3 ex{1, 0, 0}, ey{0, 1, 0}, ez{0, 0, 1};  // local axes in the body frame, orthonormal and right-handed (tracked parts: set by pose())
  // half extents along ex, ey, ez (m). Prism: apothem scale x, y and half height. Cylinder: radii x, y and half length (axis ez).
  // Dish: an open paraboloid shell z = x^2 + y^2 in scaled units, vertex at `centre`, rim radius half.x (= half.y) at depth half.z, opening towards +ez.
  Vec3 half;
  int mat = kWhite;
  Track track = Track::Fixed;
  Vec3 hinge;        // tracked parts: the joint axis in the body frame (unit)
  double reach = 0;  // tracked parts: centre = pivot + reach * (long axis, local y)
};

struct Model {
  std::string_view key;
  std::vector<Part> parts;
  double bound = 0;  // radius of a sphere about the body origin that holds every part in every pose (m)
  double core = 0;   // the main body's radius (m), what a close-up frames and how near the camera may come; 0 = bound. Smaller for a craft with
                     // long booms (Voyager's 13 m magnetometer boom): the camera may then pass through a boom, which a ray from inside a solid never hits
  double view_radius() const { return core > 0 ? core : bound; }
};

// ---- helpers to build parts ------------------------------------------------------------------------------------------------------------------
namespace detail {
// any unit vector perpendicular to a (unit)
inline Vec3 perp(Vec3 a) {
  const Vec3 t = std::abs(a.x) < 0.9 ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
  return normalize(cross(a, t));
}
// a part whose local z is `axis` (unit) and local x is `xhint` made perpendicular to it
inline Part oriented(Kind k, Vec3 centre, Vec3 axis, Vec3 xhint, Vec3 half, int mat, int sides = 4) {
  Part p;
  p.kind = k;
  p.sides = sides;
  p.centre = centre;
  p.ez = normalize(axis);
  Vec3 x = xhint - dot(xhint, p.ez) * p.ez;
  p.ex = norm(x) > 1e-9 ? normalize(x) : perp(p.ez);
  p.ey = cross(p.ez, p.ex);
  p.half = half;
  p.mat = mat;
  return p;
}
inline Part box(Vec3 centre, Vec3 half, int mat) { return oriented(Kind::Prism, centre, {0, 0, 1}, {1, 0, 0}, half, mat); }
// a cylinder of radius r between the points a and b
inline Part rod(Vec3 a, Vec3 b, double r, int mat) {
  const Vec3 d = b - a;
  return oriented(Kind::Cylinder, 0.5 * (a + b), d, perp(normalize(d)), {r, r, 0.5 * norm(d)}, mat);
}
// a cylinder of radius r and length len centred at c along axis
inline Part drum(Vec3 c, Vec3 axis, double r, double len, int mat) { return oriented(Kind::Cylinder, c, axis, detail::perp(normalize(axis)), {r, r, 0.5 * len}, mat); }
inline Part dish(Vec3 vertex, Vec3 boresight, double rim_radius, double depth, int mat) {
  return oriented(Kind::Dish, vertex, boresight, perp(normalize(boresight)), {rim_radius, rim_radius, depth}, mat);
}
// a flat panel (box) that tracks the Sun from a pivot
inline Part wing(Vec3 pivot, Track tr, Vec3 hinge, double reach, double half_width, double half_length, double half_thick, int mat) {
  Part p;
  p.kind = Kind::Prism;
  p.sides = 4;
  p.centre = pivot;
  p.half = {half_width, half_length, half_thick};
  p.mat = mat;
  p.track = tr;
  p.hinge = normalize(hinge);
  p.reach = reach;
  p.ey = tr == Track::SunAboutHinge ? p.hinge : perp(p.hinge);  // a valid frame before pose() turns it
  p.ez = perp(p.ey);
  p.ex = cross(p.ey, p.ez);
  return p;
}
// an upper bound on the distance from the body origin of any point of a fixed part
inline double reach_of(const Part& p) {
  const double k = p.kind == Kind::Prism ? 1.0 / std::cos(M_PI / std::max(p.sides, 3)) : 1.0;  // a polygon's corner is apothem / cos(pi / n) out
  return norm(p.centre) + std::sqrt(k * k * (p.half.x * p.half.x + p.half.y * p.half.y) + p.half.z * p.half.z);
}
}  // namespace detail

// ---- the models -----------------------------------------------------------------------------------------------------------------------------
// Body frames:
//   ISS: x forward (the velocity in its usual +XVV attitude), y starboard, z nadir; the pressurised modules along x, the truss along y above them.
//   Hubble: z = V1 (the aperture), y = V2 (the solar-array mast), x = V3.
//   Voyager, New Horizons: z = the high-gain antenna's boresight. Parker: z = the heat shield's normal. JWST: z = the sunshield's normal (to the Sun),
//   x = the telescope's boresight.
inline Model build_iss() {
  using namespace detail;
  Model m{"iss", {}, 0};
  auto& P = m.parts;
  const Vec3 X{1, 0, 0}, Y{0, 1, 0}, Z{0, 0, 1};
  // the integrated truss: 94 m (NASA, "Truss Length: 310 feet (94 meters)"), above the US Lab (S0 sits on Destiny's zenith side)
  const double tz = -4.5, tx = 4.0;
  P.push_back(box({tx, 0, tz}, {1.6, 47.0, 1.6}, kGrey));
  // eight solar-array wings, two per photovoltaic module (P4, P6, S4, S6), extending in opposite directions from the truss; 73 m tip to tip
  // across a module's two wings (NASA, "Solar Array Length: 239 feet across both longitudinally aligned arrays (73 meters)"); the outer edges
  // of the outer wings 109 m apart (NASA, "The solar array wingspan (356 feet, 109 meters)"). Wing width 12 m.
  for (const double y : {-48.5, -33.5, 33.5, 48.5})
    for (const double side : {-1.0, 1.0}) P.push_back(wing({tx, y, tz}, Track::SunTwoAxis, Y, side * 19.0, 6.0, 17.5, 0.05, kCellAmber));
  // the main heat-rejection radiators on S1 and P1, hanging towards nadir (fixed here; the real ones turn edge-on to the Sun)
  for (const double y : {-21.5, 21.5}) P.push_back(box({tx, y, tz + 1.6 + 11.0}, {0.1, 3.5, 11.0}, kWhite));
  // pressurised modules (lengths and diameters from the module descriptions; positions schematic)
  P.push_back(drum({4.0, 0, 0}, X, 2.135, 8.53, kWhite));            // Destiny
  P.push_back(drum({11.865, 0, 0}, X, 2.2, 7.2, kWhite));            // Harmony (Node 2)
  P.push_back(drum({16.465, 0, 0}, X, 0.95, 2.0, kGrey));            // PMA-2 and docking adapter
  P.push_back(drum({11.865, 5.6355, 0}, Y, 2.24, 6.871, kWhite));    // Columbus
  P.push_back(drum({11.865, -7.795, 0}, Y, 2.195, 11.19, kWhite));   // Kibo pressurised module
  P.push_back(box({11.865, -15.89, 0}, {2.6, 2.5, 1.9}, kGrey));     // Kibo exposed facility
  P.push_back(drum({-3.0, 0, 0}, X, 2.285, 5.47, kWhite));           // Unity (Node 1)
  P.push_back(drum({-3.0, -5.635, 0}, Y, 2.24, 6.7, kWhite));        // Tranquility (Node 3)
  P.push_back(drum({-3.0, -5.635, 2.99}, Z, 1.475, 1.5, kGrey));     // Cupola, on Tranquility's Earth-facing port
  P.push_back(drum({-6.935, 0, 0}, X, 0.95, 2.4, kGrey));            // PMA-1
  P.push_back(drum({-14.415, 0, 0}, X, 2.05, 12.56, kWhite));        // Zarya
  P.push_back(drum({-27.245, 0, 0}, X, 2.075, 13.1, kWhite));        // Zvezda
  P.push_back(drum({-21.7, 0, 8.56}, Z, 2.125, 13.12, kWhite));      // Nauka, on Zvezda's nadir port
  // Zvezda's two arrays, turning about y
  for (const double side : {-1.0, 1.0}) P.push_back(wing({-30.0, 0, 0}, Track::SunAboutHinge, Y, side * 8.8, 1.65, 6.4, 0.03, kCellBlue));
  m.core = 55.0;  // the bound (86 m) allows any array pose; the wing tips are at most 69 m out
  return m;
}

inline Model build_hubble() {
  using namespace detail;
  Model m{"hubble", {}, 0};
  auto& P = m.parts;
  const Vec3 X{1, 0, 0}, Y{0, 1, 0}, Z{0, 0, 1};
  // 13.2 m long (NASA: 43.5 feet), 4.2 m across (ESA fact sheet): the aft shroud and equipment section, then the narrower forward shell and light shield
  P.push_back(drum({0, 0, -4.1}, Z, 2.1, 5.0, kSilverFoil));
  P.push_back(drum({0, 0, 2.5}, Z, 1.55, 8.2, kSilverFoil));
  // the aperture door, open beside the aperture
  P.push_back(drum({1.7, 0, 6.6 + 1.0}, X, 1.55, 0.12, kSilverFoil));
  // two solar arrays, 2.45 m x 7.56 m each (ESA fact sheet), on a mast along V2, turning about it
  for (const double side : {-1.0, 1.0}) P.push_back(wing({0, 0, -1.6}, Track::SunAboutHinge, Y, side * 6.3, 1.225, 3.78, 0.03, kCellBlue));
  // the two high-gain antennas on their masts (schematic)
  for (const double side : {-1.0, 1.0}) {
    P.push_back(rod({side * 1.55, 0, 1.0}, {side * 4.6, 0, 1.0}, 0.06, kGrey));
    P.push_back(dish({side * 4.6, 0, 1.0}, side * X, 0.65, 0.18, kWhite));
  }
  return m;
}

inline Model build_voyager() {
  using namespace detail;
  Model m{"voyager", {}, 0};
  auto& P = m.parts;
  const Vec3 X{1, 0, 0}, Z{0, 0, 1};
  // the ten-sided bus under the 3.7 m high-gain antenna (JPL, Voyager: "10-sided bus mounted beneath 3.7 m high gain antenna"); 1.78 m across, 0.47 m tall
  P.push_back(oriented(Kind::Prism, {0, 0, 0}, Z, X, {0.89, 0.89, 0.235}, kBlack, 10));
  P.push_back(dish({0, 0, 0.26}, Z, 1.83, 0.6, kWhite));
  P.push_back(drum({0, 0, 1.4}, Z, 0.25, 0.08, kWhite));                       // subreflector
  P.push_back(rod({0.89, 0, -0.1}, {3.2, 0, -0.1}, 0.06, kGrey));               // science boom
  P.push_back(box({3.4, 0, -0.1}, {0.3, 0.35, 0.4}, kGrey));                    // scan platform
  P.push_back(rod({-0.89, 0, -0.1}, {-3.8, 0, -0.1}, 0.05, kGrey));             // RTG boom
  for (const double x : {-2.2, -2.85, -3.5}) P.push_back(drum({x, 0, -0.1}, X, 0.2, 0.58, kBlack));  // three RTGs
  P.push_back(rod({0, 0.89, 0}, {0, 13.89, 0}, 0.1, kGrey));                    // magnetometer boom, 13 m (JPL)
  m.core = 4.5;  // the dish, the bus and the science and RTG booms
  return m;
}

inline Model build_new_horizons() {
  using namespace detail;
  Model m{"newhorizons", {}, 0};
  auto& P = m.parts;
  const Vec3 X{1, 0, 0}, Z{0, 0, 1};
  // a triangular body about 0.7 m thick and 2 m across, the 2.1 m dish on top (JHU APL), the RTG sticking out of one corner
  P.push_back(oriented(Kind::Prism, {0, 0, 0}, Z, X, {0.7, 0.577, 0.35}, kGoldFoil, 3));
  P.push_back(dish({0, 0, 0.35}, Z, 1.05, 0.3, kWhite));
  P.push_back(drum({-1.4 - 0.57, 0, 0}, X, 0.21, 1.14, kBlack));
  return m;
}

inline Model build_parker() {
  using namespace detail;
  Model m{"parker", {}, 0};
  auto& P = m.parts;
  const Vec3 X{1, 0, 0}, Z{0, 0, 1};
  // the heat shield: 8 feet (2.4 m) across, a 4.5-inch (11.43 cm) carbon-foam sandwich, white on the Sun side (NASA); the craft about 3 m tall
  P.push_back(drum({0, 0, 0}, Z, 1.2, 0.1143, kCarbon));
  P.push_back(drum({0, 0, 0.0672}, Z, 1.2, 0.02, kAlumina));
  P.push_back(oriented(Kind::Prism, {0, 0, -1.75}, Z, X, {0.5, 0.5, 1.15}, kGrey, 6));  // the bus, about 1 m across below the cooling system
  for (const double side : {-1.0, 1.0}) P.push_back(box({side * 0.85, 0, -0.9}, {0.3, 0.35, 0.02}, kCellBlue));  // arrays, in the shield's shadow
  return m;
}

inline Model build_jwst() {
  using namespace detail;
  Model m{"jwst", {}, 0};
  auto& P = m.parts;
  const Vec3 X{1, 0, 0}, Y{0, 1, 0}, Z{0, 0, 1};
  // five sunshield layers, 21.197 m x 14.162 m: a hexagon (corners along the long axis, x) scaled to those sizes
  for (int k = 0; k < 5; ++k) P.push_back(oriented(Kind::Prism, {0, 0, -0.25 * k}, Z, -1.0 * Y, {7.081, 21.197 / 2 / (1 / std::cos(M_PI / 6)), 0.01}, kSunshield, 6));
  P.push_back(box({0, 0, 0.75}, {1.0, 1.0, 0.65}, kBlack));                 // the spacecraft bus on the Sun side
  P.push_back(box({0, -3.9, 1.2}, {1.0, 2.9, 0.03}, kCellBlue));            // its solar array, facing the Sun
  // the primary mirror: 18 hexagonal segments 1.32 m flat to flat (NASA), in the y-z plane facing +x, 7 mm apart
  const Vec3 mc{-1.0, 0, -5.1};
  const double p = 1.32 + 0.007;
  std::vector<std::array<double, 2>> cells;
  for (int k = 0; k < 6; ++k) {
    const double a = M_PI / 3 * k, b = a + M_PI / 6;
    cells.push_back({p * std::cos(a), p * std::sin(a)});
    cells.push_back({2 * p * std::cos(a), 2 * p * std::sin(a)});
    cells.push_back({std::sqrt(3.0) * p * std::cos(b), std::sqrt(3.0) * p * std::sin(b)});
  }
  for (const auto& c : cells) P.push_back(oriented(Kind::Prism, mc + c[0] * Y + c[1] * Z, X, Y, {0.66, 0.66, 0.03}, kMirrorGold, 6));
  // the 0.74 m secondary on three struts, 7.2 m in front of the primary
  const Vec3 sm = mc + 7.2 * X;
  P.push_back(drum(sm, X, 0.37, 0.08, kMirrorGold));
  P.push_back(rod(mc + 3.2 * Z, sm, 0.05, kGrey));
  P.push_back(rod(mc - 1.6 * Z + 2.8 * Y, sm, 0.05, kGrey));
  P.push_back(rod(mc - 1.6 * Z - 2.8 * Y, sm, 0.05, kGrey));
  P.push_back(box(mc - 1.2 * X + 0.6 * Z, {1.0, 1.0, 1.4}, kBlack));        // instruments behind the primary
  m.core = 11.0;  // the sunshield's corners are 10.6 m out
  return m;
}

// the model of a craft by its key in probes::catalogue() or satellites::catalogue(); nullptr when there is none
inline const Model* model(std::string_view key) {
  static const std::array<Model, 6> models = [] {
    std::array<Model, 6> a = {build_iss(), build_hubble(), build_voyager(), build_new_horizons(), build_parker(), build_jwst()};
    for (Model& m : a)
      for (const Part& p : m.parts) {
        double r;
        if (p.track == Track::Fixed) r = detail::reach_of(p);
        else r = norm(p.centre) + std::abs(p.reach) + norm(p.half);  // any orientation
        m.bound = std::max(m.bound, r);
      }
    return a;
  }();
  if (key == "iss") return &models[0];
  if (key == "hubble") return &models[1];
  if (key == "voyager1" || key == "voyager2") return &models[2];
  if (key == "newhorizons") return &models[3];
  if (key == "parker") return &models[4];
  if (key == "jwst") return &models[5];
  return nullptr;
}

// ---- attitude --------------------------------------------------------------------------------------------------------------------------------
struct Axes {
  Vec3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1};  // the body axes in the ICRF
  Vec3 to_icrf(Vec3 b) const { return b.x * x + b.y * y + b.z * z; }
  Vec3 to_body(Vec3 v) const { return {dot(v, x), dot(v, y), dot(v, z)}; }
};
// Where the craft is and what it can point at (ICRF, barycentric, m and m/s)
struct Context {
  Vec3 r, v;           // the craft
  Vec3 sun;            // the Sun's centre
  Vec3 earth, earth_v; // the Earth's centre and velocity
};
// Canopus, the roll reference of the Voyagers' star tracker (ICRS: RA 6h 23m 57.1s, Dec -52 deg 41' 44")
inline Vec3 canopus() {
  const double ra = (6 + 23 / 60.0 + 57.1 / 3600.0) * 15 * M_PI / 180, dec = -(52 + 41 / 60.0 + 44 / 3600.0) * M_PI / 180;
  return {std::cos(dec) * std::cos(ra), std::cos(dec) * std::sin(ra), std::sin(dec)};
}
inline Vec3 ecliptic_north() {
  const double eps = 84381.406 / 3600.0 * M_PI / 180;  // IAU 2006 obliquity at J2000
  return {0, -std::sin(eps), std::cos(eps)};
}
// z along `primary`; x as close to `ref` as the plane perpendicular to z allows (`fallback` when ref is parallel to z)
inline Axes frame_from(Vec3 primary, Vec3 ref, Vec3 fallback) {
  Axes a;
  a.z = normalize(primary);
  Vec3 x = ref - dot(ref, a.z) * a.z;
  if (norm(x) < 1e-9) x = fallback - dot(fallback, a.z) * a.z;
  if (norm(x) < 1e-9) x = detail::perp(a.z);
  a.x = normalize(x);
  a.y = cross(a.z, a.x);
  return a;
}
// The attitude rules (what the app shows; the real crafts follow their own timelines):
//   ISS: the usual +XVV attitude, x along the velocity, z to nadir (local vertical, local horizontal).
//   Hubble: the aperture perpendicular to the Sun, as near the zenith as that allows (Hubble keeps more than 50 deg from the Sun; its real
//     target is unknown to the app), the Sun in the V1-V3 plane so the arrays can face it.
//   Voyager 1 and 2, New Horizons: the high-gain antenna to the Earth, roll about that line held on Canopus.
//   Parker Solar Probe: the heat shield to the Sun. JWST: the sunshield to the Sun, the telescope towards the north ecliptic pole (in its
//     continuous viewing zone).
inline Axes attitude(std::string_view key, const Context& c) {
  const Vec3 to_sun = normalize(c.sun - c.r);
  if (key == "iss") {
    const Vec3 r = c.r - c.earth, v = c.v - c.earth_v;
    Axes a;
    a.z = -1.0 * normalize(r);
    a.y = -1.0 * normalize(cross(r, v));
    a.x = cross(a.y, a.z);
    return a;
  }
  if (key == "hubble") {
    const Vec3 r = c.r - c.earth, v = c.v - c.earth_v;
    const Vec3 zen = normalize(r);
    Vec3 v1 = zen - dot(zen, to_sun) * to_sun;  // as close to the zenith as is perpendicular to the Sun
    if (norm(v1) < 1e-6) v1 = cross(to_sun, cross(r, v));  // the Sun overhead: along the track instead
    return frame_from(v1, -1.0 * to_sun, cross(r, v));  // x (V3) away from the Sun
  }
  if (key == "voyager1" || key == "voyager2" || key == "newhorizons") return frame_from(c.earth - c.r, canopus(), ecliptic_north());
  if (key == "parker") return frame_from(to_sun, ecliptic_north(), canopus());
  if (key == "jwst") {
    // z to the Sun; the boresight x towards the north ecliptic pole
    return frame_from(to_sun, ecliptic_north(), canopus());
  }
  return frame_from(to_sun, ecliptic_north(), canopus());
}

// The parts in the body frame for a Sun direction s_body (unit, body frame): tracked parts turned, their centres moved out along their long axis.
inline std::vector<Part> pose(const Model& m, Vec3 s_body) {
  std::vector<Part> out = m.parts;
  for (Part& p : out) {
    if (p.track == Track::Fixed) continue;
    const Vec3 pivot = p.centre;
    if (p.track == Track::SunAboutHinge) {
      p.ey = p.hinge;
      Vec3 n = s_body - dot(s_body, p.hinge) * p.hinge;
      if (norm(n) > 1e-9) p.ez = normalize(n);
      p.ex = cross(p.ey, p.ez);
    } else {
      Vec3 l = cross(p.hinge, s_body);
      if (norm(l) > 1e-9) {
        p.ey = normalize(l);
        p.ez = s_body;
        p.ex = cross(p.ey, p.ez);
      }
    }
    p.centre = pivot + p.reach * p.ey;
  }
  return out;
}

// ---- ray casting (mirrored by shaders/scene.frag) ----------------------------------------------------------------------------------------------
// The first point where the ray o + t d (t > tmin) meets the part: t and the unit normal there (for a dish, facing the ray). Parts are solids, except
// the dish, a thin shell: a ray that starts inside a solid does not hit it.
inline bool hit(const Part& p, Vec3 o_in, Vec3 d, double tmin_in, double& t, Vec3& n) {
  // start at the ray's closest approach to the part's centre: small numbers, which the shader's floats need (the same steps here)
  const double tc = dot(p.centre - o_in, d);
  const Vec3 o = o_in + tc * d;
  const double tmin = tmin_in - tc;
  const Vec3 rel = o - p.centre;
  const double rb = norm(p.half) * (p.kind == Kind::Prism ? 1.0 / std::cos(M_PI / p.sides) : 1.0);  // a sphere about the centre that holds the part
  if (dot(rel, rel) > rb * rb) return false;                                                     // the ray's line passes outside it
  const Vec3 q0{dot(rel, p.ex) / p.half.x, dot(rel, p.ey) / p.half.y, dot(rel, p.ez) / p.half.z};
  const Vec3 qd{dot(d, p.ex) / p.half.x, dot(d, p.ey) / p.half.y, dot(d, p.ez) / p.half.z};
  auto world = [&](Vec3 g) { return normalize((g.x / p.half.x) * p.ex + (g.y / p.half.y) * p.ey + (g.z / p.half.z) * p.ez); };
  constexpr double inf = std::numeric_limits<double>::infinity();
  if (p.kind == Kind::Dish) {
    // x^2 + y^2 - z = 0 with 0 <= z <= 1
    const double a = qd.x * qd.x + qd.y * qd.y, b = 2 * (q0.x * qd.x + q0.y * qd.y) - qd.z, c = q0.x * q0.x + q0.y * q0.y - q0.z;
    double r[2];
    int nr = 0;
    if (std::abs(a) < 1e-15) {
      if (std::abs(b) > 1e-15) r[nr++] = -c / b;
    } else {
      const double disc = b * b - 4 * a * c;
      if (disc < 0) return false;
      const double sq = std::sqrt(disc);
      const double qq = -0.5 * (b + (b >= 0 ? sq : -sq));  // the stable pair of roots
      r[nr++] = qq / a;
      if (std::abs(qq) > 0) r[nr++] = c / qq;
      if (nr == 2 && r[1] < r[0]) std::swap(r[0], r[1]);
    }
    for (int k = 0; k < nr; ++k) {
      if (r[k] <= tmin) continue;
      const double z = q0.z + r[k] * qd.z;
      if (z < 0 || z > 1) continue;
      const Vec3 q = q0 + r[k] * qd;
      t = r[k] + tc;
      n = world({2 * q.x, 2 * q.y, -1});
      if (dot(n, d) > 0) n = -1.0 * n;
      return true;
    }
    return false;
  }
  double t0 = -inf, t1 = inf;
  Vec3 g;  // the gradient (scaled frame) of the face the ray enters by
  auto slab = [&](Vec3 k) {  // the half-space k . q <= 1
    const double num = 1 - dot(k, q0), den = dot(k, qd);
    if (std::abs(den) < 1e-300) return num >= 0;
    const double tt = num / den;
    if (den < 0) { if (tt > t0) { t0 = tt; g = k; } }
    else t1 = std::min(t1, tt);
    return true;
  };
  if (!slab({0, 0, 1}) || !slab({0, 0, -1})) return false;
  if (p.kind == Kind::Prism) {
    for (int j = 0; j < p.sides; ++j) {
      const double a = 2 * M_PI * j / p.sides;
      if (!slab({std::cos(a), std::sin(a), 0})) return false;
    }
  } else {  // cylinder x^2 + y^2 <= 1
    const double a = qd.x * qd.x + qd.y * qd.y, b = q0.x * qd.x + q0.y * qd.y, c = q0.x * q0.x + q0.y * q0.y - 1;
    if (a < 1e-300) {
      if (c > 0) return false;
    } else {
      const double disc = b * b - a * c;
      if (disc <= 0) return false;
      const double sq = std::sqrt(disc);
      const double ta = (-b - sq) / a, tb = (-b + sq) / a;
      if (ta > t0) { t0 = ta; const Vec3 q = q0 + ta * qd; g = {q.x, q.y, 0}; }
      t1 = std::min(t1, tb);
    }
  }
  if (t0 >= t1 || t0 <= tmin) return false;
  t = t0 + tc;
  n = world(g);
  return true;
}

struct Hit {
  double t = std::numeric_limits<double>::infinity();
  int part = -1;
  Vec3 n;
};
inline Hit cast(const std::vector<Part>& parts, Vec3 o, Vec3 d, double tmin = 0) {
  Hit h;
  for (size_t k = 0; k < parts.size(); ++k) {
    double t;
    Vec3 n;
    if (hit(parts[k], o, d, tmin, t, n) && t < h.t) { h.t = t; h.part = int(k); h.n = n; }
  }
  return h;
}

// ---- light ---------------------------------------------------------------------------------------------------------------------------------
// View factor from a small flat surface to a sphere (the share of the surface's hemisphere, cosine-weighted, that the sphere fills): the sphere's
// angular radius rho (given as sin rho), its centre at angle theta from the surface normal (given as cos theta). Howell's catalogue, "plane element
// to sphere, element tilted": cos theta sin^2 rho while the whole sphere is above the surface's horizon, 0 when all of it is below, and in between
//   1/2 - asin(cos rho / sin theta) / pi + (sin^2 rho cos theta acos(-cot rho cot theta) - cos rho sqrt(sin^2 rho - cos^2 theta)) / pi.
// tests/test_craft.cpp checks it against a direct integral over the sphere's disc.
inline double sphere_view_factor(double cos_theta, double sin_rho) {
  if (sin_rho <= 0) return 0;
  sin_rho = std::min(sin_rho, 1.0);
  cos_theta = std::clamp(cos_theta, -1.0, 1.0);
  const double s2 = sin_rho * sin_rho, cos_rho = std::sqrt(std::max(0.0, 1 - s2));
  if (cos_theta >= sin_rho) return cos_theta * s2;
  if (cos_theta <= -sin_rho) return 0;
  const double sin_theta = std::sqrt(std::max(0.0, 1 - cos_theta * cos_theta));
  const double cot_rho = cos_rho / sin_rho, cot_theta = cos_theta / sin_theta;
  const double f = 0.5 - std::asin(std::clamp(cos_rho / sin_theta, -1.0, 1.0)) / M_PI +
                   (s2 * cos_theta * std::acos(std::clamp(-cot_rho * cot_theta, -1.0, 1.0)) - cos_rho * std::sqrt(std::max(0.0, s2 - cos_theta * cos_theta))) / M_PI;
  return std::max(f, 0.0);
}

// What lights a craft (shader units: a Lambert surface of albedo a under sunlight of relative irradiance E at incidence i has radiance a E cos i)
struct Light {
  Vec3 sun{1, 0, 0};    // unit, to the Sun
  double sun_irr = 0;   // irradiance relative to 1 au, times the visible fraction of the Sun's disc (eclipses)
  Vec3 shine{1, 0, 0};  // unit, to the planet that lights the craft
  double shine_rad = 0; // that planet's mean radiance over its disc, seen from the craft
  double shine_sin_rho = 0;  // sin of its angular radius (0 = none)
};
// Radiance of part k at the point P (any frame shared with parts and light) with unit normal n facing the viewer, seen along d: Lambert plus a
// normalised Blinn-Phong lobe in direct sunlight (unless another part, or a dish itself, blocks the Sun), plus the planet's light on the diffuse part.
// `mat`: the part's material when the caller has it from elsewhere (the selftest reads it back from the shader's parameters)
inline Vec3 radiance(const std::vector<Part>& parts, int k, Vec3 P, Vec3 n, Vec3 d, const Light& L, bool shadows = true, const Material* mat = nullptr) {
  const Material& m = mat ? *mat : materials()[size_t(parts[size_t(k)].mat)];
  Vec3 out{0, 0, 0};
  const double cs = dot(n, L.sun);
  if (cs > 0 && L.sun_irr > 0) {
    bool lit = true;
    if (shadows) {
      const Vec3 o = P + 1e-3 * n;
      for (size_t j = 0; j < parts.size() && lit; ++j) {
        if (int(j) == k && parts[j].kind != Kind::Dish) continue;
        double t;
        Vec3 nn;
        if (hit(parts[j], o, L.sun, 0.0, t, nn)) lit = false;
      }
    }
    if (lit) {
      const Vec3 h = normalize(L.sun - d);
      const double sp = (m.shininess + 8) / 8 * std::pow(std::max(dot(n, h), 0.0), m.shininess);
      out = out + (L.sun_irr * cs) * Vec3{m.albedo.x + m.spec.x * sp, m.albedo.y + m.spec.y * sp, m.albedo.z + m.spec.z * sp};
    }
  }
  if (L.shine_sin_rho > 0 && L.shine_rad > 0) {
    const double e = L.shine_rad * sphere_view_factor(dot(n, L.shine), L.shine_sin_rho);
    out = out + Vec3{m.albedo.x * e, m.albedo.y * e, m.albedo.z * e};
  }
  return out;
}

// Mean radiance over the disc of a Lambert sphere of albedo A under relative irradiance E, seen at phase angle f (shader units): (2/3) A E Phi(f),
// Phi(f) = (sin f + (pi - f) cos f) / pi (the same law as the shader's unresolved points)
inline double lambert_disc_radiance(double A, double E, double cos_phase) {
  const double cf = std::clamp(cos_phase, -1.0, 1.0), f = std::acos(cf);
  return (2.0 / 3.0) * A * E * (std::sin(f) + (M_PI - f) * cf) / M_PI;
}

}  // namespace ohop::craft
