#pragma once
// Body catalogue and on-rails positions (P2): the Sun, the eight planets, Pluto and the Moon on mean Keplerian elements with secular rates.
//
// Sources and status (all PROVISIONAL: P3 replaces positions with Chebyshev fits of JPL Horizons states and checks them against fixtures)
//  - Planets: E. M. Standish, "Keplerian Elements for Approximate Positions of the Major Planets", JPL SSD, Table 1 (1800-2050, mean
//    ecliptic and equinox of J2000). The Earth row is the Earth-Moon barycentre, so Earth is off by up to ~4700 km. Pluto is not in that
//    table: the values are the older JPL mean elements, kept until P3.
//  - Moon: Meeus mean elements (Astronomical Algorithms, ch. 47), relative to Earth; the plane is the mean ecliptic of date, here taken as J2000.
//  - P3: with a baked ephemeris loaded (set_ephemeris) positions come from JPL Horizons Chebyshev fits (1977-2040, barycentric, ICRF); the mean
//    elements are only the fallback, and the Galilean moons, Titan, Triton and Charon exist only with the ephemeris (no fallback elements).
//    GM values are from Horizons OBJ_DATA (planet-only GM for the planets); the new moons' radii are Horizons mean radii.
//  - Radii: IAU/JPL mean radii (https://ssd.jpl.nasa.gov/planets/phys_par.html). GM = G M with the masses on that page; Sun and Moon use GM directly.
//  - Albedos: approximate Bond albedos (NASA fact sheets), for lit-sphere brightness only until real textures arrive in P3.
//  - Without the ephemeris the Sun is fixed at the origin; the true Sun-barycentre offset is up to ~1.5 solar radii.
//  - v3 small moons (Phobos, Deimos, Mimas, Enceladus, Tethys, Dione, Rhea, Iapetus, Miranda, Ariel, Umbriel, Titania, Oberon): positions only from
//    data/ephemeris/moons.obe (set_moon_ephemeris). There every series is relative to the barycentre of the planet's system, the planet's centre
//    included ("<planet>_c"); a moon is drawn at planet (planets' file) + moon - <planet>_c, a local difference inside the satellite solution
//    (tools/bake_ephemeris.py explains why). Without the file they do not exist (exists() is false) instead of sitting on their planet. GM and mean radius from Horizons OBJ_DATA; Phobos and Deimos are drawn as triaxial ellipsoids (triaxial_radii, pck00011).
#include <array>
#include <cctype>
#include <cmath>
#include <string>
#include <string_view>

#include "ephemeris.hpp"
#include "kepler.hpp"
#include "timebase.hpp"

namespace ohop::bodies {

constexpr double kAu = 1.495978707e11;       // m
constexpr double kG = 6.6743e-11;            // m^3 kg^-1 s^-2
constexpr double kObliquity = 84381.448 / 3600.0 * 3.14159265358979323846 / 180.0;  // IAU 2006 mean obliquity at J2000, rad
constexpr double kDeg = 3.14159265358979323846 / 180.0;
constexpr double kCentury = 36525.0 * 86400.0;  // s

// Mean elements and their linear rates per Julian century: a (au), e, inclination (deg), mean longitude L, longitude of perihelion, longitude of the node (deg)
struct MeanElements {
  double a0, a1, e0, e1, I0, I1, L0, L1, w0, w1, O0, O1;
};

struct Body {
  std::string_view name;
  int parent;           // index into the catalogue, -1 for the root
  double gm;            // m^3/s^2
  double radius;        // m, mean radius
  double albedo;        // Bond, approximate
  bool emissive;        // drawn as a self-luminous disc
  MeanElements el;      // relative to the parent, in the ecliptic frame; unused for the root
};

constexpr size_t kCount = 31;

inline const std::array<Body, kCount>& catalogue() {
  static const std::array<Body, kCount> c = {{
      {"sun", -1, 1.32712440041939e20, 6.957e8, 0.0, true, {}},
      {"mercury", 0, 22031.86855e9, 2439.4e3, 0.088, false, {0.38709927, 0.00000037, 0.20563593, 0.00001906, 7.00497902, -0.00594749, 252.25032350, 149472.67411175, 77.45779628, 0.16047689, 48.33076593, -0.12534081}},
      {"venus", 0, 324858.592e9, 6051.8e3, 0.76, false, {0.72333566, 0.00000390, 0.00677672, -0.00004107, 3.39467605, -0.00078890, 181.97909950, 58517.81538729, 131.60246718, 0.00268329, 76.67984255, -0.27769418}},
      {"earth", 0, 398600.435436e9, 6371.0084e3, 0.306, false, {1.00000261, 0.00000562, 0.01671123, -0.00004392, -0.00001531, -0.01294668, 100.46457166, 35999.37244981, 102.93768193, 0.32327364, 0.0, 0.0}},
      {"mars", 0, 42828.375662e9, 3389.5e3, 0.25, false, {1.52371034, 0.00001847, 0.09339410, 0.00007882, 1.84969142, -0.00813131, -4.55343205, 19140.30268499, -23.94362959, 0.44441088, 49.55953891, -0.29257343}},
      {"jupiter", 0, 126686531.900e9, 69911e3, 0.343, false, {5.20288700, -0.00011607, 0.04838624, -0.00013253, 1.30439695, -0.00183714, 34.39644051, 3034.74612775, 14.72847983, 0.21252668, 100.47390909, 0.20469106}},
      {"saturn", 0, 37931206.234e9, 58232e3, 0.342, false, {9.53667594, -0.00125060, 0.05386179, -0.00050991, 2.48599187, 0.00193609, 49.95424423, 1222.49362201, 92.59887831, -0.41897216, 113.66242448, -0.28867794}},
      {"uranus", 0, 5793950.6103e9, 25362e3, 0.300, false, {19.18916464, -0.00196176, 0.04725744, -0.00004397, 0.77263783, -0.00242939, 313.23810451, 428.48202785, 170.95427630, 0.40805281, 74.01692503, 0.04240589}},
      {"neptune", 0, 6835099.97e9, 24622e3, 0.290, false, {30.06992276, 0.00026291, 0.00859048, 0.00005105, 1.77004347, 0.00035372, -55.12002969, 218.45945325, 44.96476227, -0.32241464, 131.78422574, -0.00508664}},
      {"pluto", 0, 869.326e9, 1188.3e3, 0.4, false, {39.48211675, -0.00031596, 0.24882730, 0.00005170, 17.14001206, 0.00004818, 238.92903833, 145.20780515, 224.06891629, -0.04062942, 110.30393684, -0.01183482}},
      {"moon", 3, 4902.800066e9, 1737.4e3, 0.11, false, {384400e3 / kAu, 0.0, 0.0549, 0.0, 5.145396, 0.0, 218.3164477, 481267.88123421, 83.3532465, 4069.0137287, 125.0445479, -1934.1362891}},
      {"io", 5, 5959.9155e9, 1821.49e3, 0.52, false, {}},
      {"europa", 5, 3202.7121e9, 1560.8e3, 0.68, false, {}},
      {"ganymede", 5, 9887.8328e9, 2631.2e3, 0.43, false, {}},
      {"callisto", 5, 7179.2834e9, 2410.3e3, 0.19, false, {}},
      {"titan", 6, 8978.14e9, 2575.5e3, 0.27, false, {}},
      {"triton", 8, 1428.495e9, 1352.6e3, 0.76, false, {}},
      {"charon", 9, 106.10e9, 606e3, 0.25, false, {}},
      // v3 small moons: GM (or mass) and mean radius from Horizons OBJ_DATA (tools/bake_ephemeris.py physical_moons, 2026-12-19). Albedos (approximate,
      // taken from the Wikipedia infoboxes on 2026-12-19, NOT checked against the papers they cite): Phobos and Deimos spherical albedo (Simonelli et
      // al. 1998; Thomas 1996), Saturn's moons bolometric Bond albedo (Enceladus Li et al. 2023, Tethys Buratti et al. 2022, Mimas/Dione/Rhea as
      // given), Uranus' moons Bond albedo (Karkoschka 2001). Iapetus: see the comment at its row.
      {"phobos", 4, 720824.0, 11048.3, 0.021, false, {}},  // mass 1.08e16 kg; radius: volumetric mean of the pck00011 axes
      {"deimos", 4, 120137.0, 6203.05, 0.027, false, {}},  // mass 1.80e15 kg
      {"mimas", 6, 2.503489e9, 198.8e3, 0.51, false, {}},
      {"enceladus", 6, 7.210367e9, 252.3e3, 0.76, false, {}},
      {"tethys", 6, 41.21e9, 536.3e3, 0.68, false, {}},
      {"dione", 6, 73.116e9, 562.5e3, 0.43, false, {}},
      {"rhea", 6, 153.94e9, 764.5e3, 0.59, false, {}},
      {"iapetus", 6, 120.52e9, 734.5e3, 0.14, false, {}},  // albedo: the middle of the infobox's spherical-albedo range 0.01-0.27 (dark leading, bright trailing side); the USGS map is brightness-normalised, so the two tones are not drawn
      {"miranda", 7, 4.3e9, 235.68e3, 0.20, false, {}},  // radius: volumetric mean of 240 x 234.2 x 232.9 km
      {"ariel", 7, 83.43e9, 578.898e3, 0.23, false, {}},
      {"umbriel", 7, 85.40e9, 584.7e3, 0.10, false, {}},
      {"titania", 7, 222.8e9, 788.9e3, 0.17, false, {}},
      {"oberon", 7, 205.34e9, 761.4e3, 0.14, false, {}},
  }};
  return c;
}

// index of the body called `name` (case-insensitive), -1 if there is none
inline int find(std::string_view name) {
  const auto& c = catalogue();
  for (size_t i = 0; i < c.size(); ++i) {
    if (c[i].name.size() != name.size()) continue;
    bool same = true;
    for (size_t k = 0; k < name.size() && same; ++k) same = std::tolower(static_cast<unsigned char>(name[k])) == c[i].name[k];
    if (same) return int(i);
  }
  return -1;
}

// Semi-axes (m) of the bodies drawn as triaxial ellipsoids, along the body-fixed x (the prime meridian: the long axis, towards the planet), y and z
// (the pole); {0, 0, 0} for a sphere. pck00011 BODY401_RADII and BODY402_RADII (IAU 2015 report).
inline Vec3 triaxial_radii(int index) {
  const std::string_view n = catalogue()[size_t(index)].name;
  if (n == "phobos") return {13.0e3, 11.4e3, 9.1e3};
  if (n == "deimos") return {7.8e3, 6.0e3, 5.1e3};
  return {0, 0, 0};
}
// the radius of the sphere that holds the body: the mean radius, or an ellipsoid's long semi-axis
inline double bounding_radius(int index) {
  const Vec3 a = triaxial_radii(index);
  return std::max(catalogue()[size_t(index)].radius, std::max(a.x, std::max(a.y, a.z)));
}

// Osculating-style elements (a in metres) at T Julian centuries after J2000, with M0 set to the mean anomaly at that moment
inline kepler::Elements mean_elements(const Body& b, double T) {
  const MeanElements& m = b.el;
  kepler::Elements e;
  const double w = m.w0 + m.w1 * T, L = m.L0 + m.L1 * T;
  e.a = (m.a0 + m.a1 * T) * kAu;
  e.e = m.e0 + m.e1 * T;
  e.inc = (m.I0 + m.I1 * T) * kDeg;
  e.node = (m.O0 + m.O1 * T) * kDeg;
  e.argp = (w - (m.O0 + m.O1 * T)) * kDeg;
  e.M0 = std::remainder((L - w) * kDeg, 2 * 3.14159265358979323846);
  return e;
}

inline Vec3 ecliptic_to_icrf(Vec3 v) {
  const double c = std::cos(kObliquity), s = std::sin(kObliquity);
  return {v.x, c * v.y - s * v.z, s * v.y + c * v.z};
}

inline bool has_elements(const Body& b) { return b.el.a0 > 0; }

// Mean-element (Keplerian) state, Sun-centred; moons without elements sit on their planet
inline kepler::State mean_state(int index, const time::Epoch& t) {
  const auto& c = catalogue();
  const Body& b = c[size_t(index)];
  if (b.parent < 0) return {{0, 0, 0}, {0, 0, 0}};
  const kepler::State par = mean_state(b.parent, t);
  if (!has_elements(b)) return par;
  const double T = time::diff(t, time::Epoch{0, 0.0}) / kCentury;
  const kepler::Elements el = mean_elements(b, T);
  const kepler::State rel = kepler::state_from_mean_anomaly(el, c[size_t(b.parent)].gm + b.gm, el.M0);
  return {par.r + ecliptic_to_icrf(rel.r), par.v + ecliptic_to_icrf(rel.v)};
}

// The active ephemeris (not owned) and, per catalogue body, its index in it (-1 = not covered); the same for the small moons' file, with the index of
// the series of the moon's planet centre (relative to the same system barycentre)
struct EphemerisBinding {
  const eph::Ephemeris* eph = nullptr;
  std::array<int, kCount> map{};
  const eph::Ephemeris* moons = nullptr;
  std::array<int, kCount> moon_map{}, moon_centre{};
  // optional override (the "what if" N-body run): returns true and fills the state when it answers
  bool (*override_fn)(void* ctx, int idx, const time::Epoch& t, kepler::State& out) = nullptr;
  void* override_ctx = nullptr;
};
inline EphemerisBinding& binding() { static EphemerisBinding b; return b; }

inline void set_ephemeris(const eph::Ephemeris* e) {
  EphemerisBinding& b = binding();
  b.eph = e;
  for (size_t i = 0; i < catalogue().size(); ++i) b.map[i] = e ? e->index(catalogue()[i].name) : -1;
}
inline const eph::Ephemeris* ephemeris() { return binding().eph; }

// the small moons' file (moons.obe); a body already in the main file keeps its series there
inline void set_moon_ephemeris(const eph::Ephemeris* e) {
  EphemerisBinding& b = binding();
  b.moons = e;
  for (size_t i = 0; i < catalogue().size(); ++i) {
    const int parent = catalogue()[i].parent;
    b.moon_map[i] = e ? e->index(catalogue()[i].name) : -1;
    b.moon_centre[i] = e && parent >= 0 ? e->index(std::string(catalogue()[size_t(parent)].name) + "_c") : -1;
    if (b.moon_centre[i] < 0) b.moon_map[i] = -1;  // a moon without its planet's centre series cannot be placed
  }
}
inline const eph::Ephemeris* moon_ephemeris() { return binding().moons; }

inline bool from_moon_file(int index, const time::Epoch& t) {
  const EphemerisBinding& b = binding();
  return b.moons && b.moon_map[size_t(index)] >= 0 && !(b.eph && b.map[size_t(index)] >= 0) && b.moons->covers(t);
}

// true if the position of this body at time t comes from the ephemeris (the main file, or the moons' file on top of its planet's position)
inline bool from_ephemeris(int index, const time::Epoch& t) {
  const EphemerisBinding& b = binding();
  if (b.eph && b.map[size_t(index)] >= 0) return b.eph->covers(t);
  return from_moon_file(index, t) && from_ephemeris(catalogue()[size_t(index)].parent, t);
}

// false for a moon that has neither mean elements nor an ephemeris series at t: it would sit at its planet's centre. The app neither draws nor lists it.
inline bool exists(int index, const time::Epoch& t) {
  const Body& b = catalogue()[size_t(index)];
  return b.parent < 0 || has_elements(b) || from_ephemeris(index, t);
}

inline void set_override(bool (*fn)(void*, int, const time::Epoch&, kepler::State&), void* ctx) {
  binding().override_fn = fn;
  binding().override_ctx = ctx;
}

// barycentric state in ICRF axes, SI units from the real sources: ephemeris where it covers, mean elements otherwise (never the override)
inline kepler::State reference_state(int index, const time::Epoch& t) {
  const EphemerisBinding& b = binding();
  if (from_ephemeris(index, t)) {
    kepler::State s;
    if (b.eph && b.map[size_t(index)] >= 0) {
      if (b.eph->state(b.map[size_t(index)], t, s)) return s;
    } else {
      kepler::State c;
      if (b.moons->state_rel(b.moon_map[size_t(index)], t, s) && b.moons->state_rel(b.moon_centre[size_t(index)], t, c)) {
        const kepler::State par = reference_state(catalogue()[size_t(index)].parent, t);
        return {par.r + (s.r - c.r), par.v + (s.v - c.v)};
      }
    }
  }
  return mean_state(index, t);
}

// what the app uses: the override (a "what if" run) if one is installed and answers, else the reference
inline kepler::State state(int index, const time::Epoch& t) {
  const EphemerisBinding& b = binding();
  kepler::State s;
  if (b.override_fn && b.override_fn(b.override_ctx, index, t, s)) return s;
  return reference_state(index, t);
}

inline Vec3 position(int index, const time::Epoch& t) { return state(index, t).r; }

}  // namespace ohop::bodies
