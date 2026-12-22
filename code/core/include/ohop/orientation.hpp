#pragma once
// Body orientation from the IAU rotational elements (pole right ascension/declination, prime-meridian angle W), as tabulated in NAIF's
// pck00011.tpc (IAU 2009 report, Archinal et al.), values copied from the kernel by tools/ (see notes/physics/03-real-positions.md).
// Linear terms for every body with a texture; periodic terms only where large: the Moon (13 angles, +-3.9 deg in W), Mars (3 terms, up to
// 1.6 deg), Neptune, the four Galilean moons (J1..J8 libration angles, up to 1.1 deg) and Triton (9 harmonics of N7, up to 32 deg in the pole).
// Smaller periodic terms (< 0.01 deg) are ignored. Titan, Pluto and Charon have none in the report.
// v3 small moons (Phobos, Deimos, six of Saturn's, five of Uranus'): every term of pck00011 (IAU 2015 report, Archinal et al. 2018), tables
// generated from the kernel by a script (BODY4/6/7_NUT_PREC_ANGLES and BODY4xx/6xx/7xx_*), checked against Horizons sub-observer points.
//
// The body-fixed axes: +z = north pole, +x towards the prime meridian.
#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

#include "timebase.hpp"
#include "vec3.hpp"

namespace ohop::orient {

constexpr double kDeg = 3.14159265358979323846 / 180.0;

struct Mat3 {
  Vec3 r0{1, 0, 0}, r1{0, 1, 0}, r2{0, 0, 1};  // rows
  Vec3 apply(Vec3 v) const { return {dot(r0, v), dot(r1, v), dot(r2, v)}; }
  Vec3 apply_transpose(Vec3 v) const { return {r0.x * v.x + r1.x * v.y + r2.x * v.z, r0.y * v.x + r1.y * v.y + r2.y * v.z, r0.z * v.x + r1.z * v.y + r2.z * v.z}; }
};

struct Elements {
  std::string_view name;
  double ra0, ra1;    // deg, deg per Julian century
  double dec0, dec1;
  double w0, w1, w2;  // deg, deg/day, deg/day^2
};

constexpr std::array<Elements, 31> kElements = {{
    {"sun", 286.13, 0, 63.87, 0, 84.176, 14.1844, 0},
    {"mercury", 281.0103, -0.0328, 61.4155, -0.0049, 329.5988, 6.1385108, 0},
    {"venus", 272.76, 0, 67.16, 0, 160.2, -1.4813688, 0},
    {"earth", 0.0, -0.641, 90.0, -0.557, 190.147, 360.9856235, 0},
    {"moon", 269.9949, 0.0031, 66.5392, 0.013, 38.3213, 13.17635815, -1.4e-12},
    {"mars", 317.269202, -0.10927547, 54.432516, -0.05827105, 176.049863, 350.891982443297, 0},
    {"jupiter", 268.056595, -0.006499, 64.495303, 0.002413, 284.95, 870.536, 0},
    {"saturn", 40.589, -0.036, 83.537, -0.004, 38.9, 810.7939024, 0},
    {"uranus", 257.311, 0, -15.175, 0, 203.81, -501.1600928, 0},
    {"neptune", 299.36, 0, 43.46, 0, 249.978, 541.1397757, 0},
    {"io", 268.05, -0.009, 64.50, 0.003, 200.39, 203.4889538, 0},
    {"europa", 268.08, -0.009, 64.51, 0.003, 36.022, 101.3747235, 0},
    {"ganymede", 268.20, -0.009, 64.57, 0.003, 44.064, 50.3176081, 0},
    {"callisto", 268.72, -0.009, 64.83, 0.003, 259.51, 21.5710715, 0},
    {"titan", 39.4827, 0, 83.4279, 0, 186.5855, 22.5769768, 0},
    {"triton", 299.36, 0, 41.17, 0, 296.53, -61.2572637, 0},
    {"pluto", 132.993, 0, -6.163, 0, 302.695, 56.3625225, 0},
    {"charon", 132.993, 0, -6.163, 0, 122.695, 56.3625225, 0},  // prime meridian 180 deg from Pluto's: Charon's 0 deg faces Pluto
    {"phobos", 317.67071657, -0.10844326, 52.88627266, -0.06134706, 35.1877444, 1128.84475928, 9.536137031212154e-09},
    {"deimos", 316.65705808, -0.10518014, 53.50992033, -0.05979094, 79.39932954, 285.16188899, 0.0},
    {"mimas", 40.66, -0.036, 83.52, -0.004, 333.46, 381.994555, 0.0},
    {"enceladus", 40.66, -0.036, 83.52, -0.004, 6.32, 262.7318996, 0.0},
    {"tethys", 40.66, -0.036, 83.52, -0.004, 8.95, 190.6979085, 0.0},
    {"dione", 40.66, -0.036, 83.52, -0.004, 357.6, 131.5349316, 0.0},
    {"rhea", 40.38, -0.036, 83.55, -0.004, 235.16, 79.6900478, 0.0},
    {"iapetus", 318.16, -3.949, 75.03, -1.143, 355.2, 4.5379572, 0.0},
    {"miranda", 257.43, 0.0, -15.08, 0.0, 30.7, -254.6906892, 0.0},
    {"ariel", 257.43, 0.0, -15.1, 0.0, 156.22, -142.8356681, 0.0},
    {"umbriel", 257.43, 0.0, -15.1, 0.0, 108.05, -86.8688923, 0.0},
    {"titania", 257.43, 0.0, -15.1, 0.0, 77.74, -41.3514316, 0.0},
    {"oberon", 257.43, 0.0, -15.1, 0.0, 6.77, -26.7394932, 0.0},
}};

// Moon: nutation/precession angles E1..E13 (deg, deg per century) and the coefficients of sin (RA, W) and cos (Dec)
constexpr double kMoonAngles[13][2] = {{125.045, -1935.5364525}, {250.089, -3871.072905}, {260.008, 475263.3328725}, {176.625, 487269.629985},
                                       {357.529, 35999.0509575}, {311.589, 964468.49931}, {134.963, 477198.869325}, {276.617, 12006.300765},
                                       {34.226, 63863.5132425}, {15.134, -5806.6093575}, {119.743, 131.84064}, {239.961, 6003.1503825},
                                       {25.053, 473327.79642}};
constexpr double kMoonRa[13] = {-3.8787, -0.1204, 0.07, -0.0172, 0.0, 0.0072, 0.0, 0.0, 0.0, -0.0052, 0.0, 0.0, 0.0043};
constexpr double kMoonDec[13] = {1.5419, 0.0239, -0.0278, 0.0068, 0.0, -0.0029, 0.0009, 0.0, 0.0, 0.0008, 0.0, 0.0, -0.0009};
constexpr double kMoonPm[13] = {3.561, 0.1208, -0.0642, 0.0158, 0.0252, -0.0066, -0.0047, -0.0046, 0.0028, 0.0052, 0.004, 0.0019, -0.0044};

// Jupiter system libration angles J1..J8 (deg, deg per century), NAIF BODY5_NUT_PREC_ANGLES; per Galilean moon the coefficients of sin Jk in RA and W
// and of cos Jk in Dec (BODY50x_NUT_PREC_*), k = 1..8
constexpr double kJupiterAngles[8][2] = {{73.32, 91472.9}, {24.62, 45137.2}, {283.90, 4850.7}, {355.80, 1191.3},
                                         {119.90, 262.1}, {229.80, 64.3}, {352.25, 2382.6}, {113.35, 6070.0}};
struct GalileanTerms { std::string_view name; double ra[8], dec[8], pm[8]; };
constexpr GalileanTerms kGalilean[4] = {
    {"io", {0, 0, 0.094, 0.024, 0, 0, 0, 0}, {0, 0, 0.040, 0.011, 0, 0, 0, 0}, {0, 0, -0.085, -0.022, 0, 0, 0, 0}},
    {"europa", {0, 0, 0, 1.086, 0.060, 0.015, 0.009, 0}, {0, 0, 0, 0.468, 0.026, 0.007, 0.002, 0}, {0, 0, 0, -0.980, -0.054, -0.014, -0.008, 0}},
    {"ganymede", {0, 0, 0, -0.037, 0.431, 0.091, 0, 0}, {0, 0, 0, -0.016, 0.186, 0.039, 0, 0}, {0, 0, 0, 0.033, -0.389, -0.082, 0, 0}},
    {"callisto", {0, 0, 0, 0, -0.068, 0.590, 0, 0.010}, {0, 0, 0, 0, -0.029, 0.254, 0, -0.004}, {0, 0, 0, 0, 0.061, -0.533, 0, -0.009}},
};
// Triton: N7 = 177.85 + 52.316 T, harmonics 1..9 (NAIF BODY801_NUT_PREC_*)
constexpr double kTritonRa[9] = {-32.35, -6.28, -2.08, -0.74, -0.28, -0.11, -0.07, -0.02, -0.01};
constexpr double kTritonDec[9] = {22.55, 2.10, 0.55, 0.16, 0.05, 0.02, 0.01, 0.0, 0.0};
constexpr double kTritonPm[9] = {22.25, 6.73, 2.05, 0.74, 0.28, 0.11, 0.05, 0.02, 0.01};

// Small moons: the nutation/precession angles of their planet's system (deg, deg per century, deg per century^2; Mars M1..M26, Saturn S1..S8,
// Uranus U1..U18) and per moon the coefficients of sin (RA, W) and cos (Dec) of each angle, from pck00011.
constexpr double kMarsSysAngles[26][3] = {{190.72646643, 15917.10818695, 0.0}, {21.4689247, 31834.27934054, 0.0}, {332.86082793, 19139.89694742, 0.0}, {394.93256437, 38280.79631835, 0.0}, {189.6327156, 41215158.1842005, 12.711923222}, {121.46893664, 660.22803474, 0.0}, {231.05028581, 660.9912354, 0.0}, {251.37314025, 1320.50145245, 0.0}, {217.98635955, 38279.9612555, 0.0}, {196.19729402, 19139.83628608, 0.0}, {198.991226, 19139.4819985, 0.0}, {226.292679, 38280.8511281, 0.0}, {249.663391, 57420.7251593, 0.0}, {266.18351, 76560.636795, 0.0}, {79.398797, 0.5042615, 0.0}, {122.433576, 19139.9407476, 0.0}, {43.058401, 38280.8753272, 0.0}, {57.663379, 57420.7517205, 0.0}, {79.476401, 76560.6495004, 0.0}, {166.325722, 0.5042615, 0.0}, {129.071773, 19140.0328244, 0.0}, {36.352167, 38281.0473591, 0.0}, {56.668646, 57420.929536, 0.0}, {67.364003, 76560.2552215, 0.0}, {104.79268, 95700.4387578, 0.0}, {95.391654, 0.5042615, 0.0}};
constexpr double kSaturnSysAngles[8][3] = {{353.32, 75706.7, 0.0}, {28.72, 75706.7, 0.0}, {177.4, -36505.5, 0.0}, {300.0, -7225.9, 0.0}, {316.45, 506.2, 0.0}, {345.2, -1016.3, 0.0}, {706.64, 151413.4, 0.0}, {57.44, 151413.4, 0.0}};
constexpr double kUranusSysAngles[18][3] = {{115.75, 54991.87, 0.0}, {141.69, 41887.66, 0.0}, {135.03, 29927.35, 0.0}, {61.77, 25733.59, 0.0}, {249.32, 24471.46, 0.0}, {43.86, 22278.41, 0.0}, {77.66, 20289.42, 0.0}, {157.36, 16652.76, 0.0}, {101.81, 12872.63, 0.0}, {138.64, 8061.81, 0.0}, {102.23, -2024.22, 0.0}, {316.41, 2863.96, 0.0}, {304.01, -51.94, 0.0}, {308.71, -93.17, 0.0}, {340.82, -75.32, 0.0}, {259.14, -504.81, 0.0}, {204.46, -4048.44, 0.0}, {632.82, 5727.92, 0.0}};
struct MoonTerms { std::string_view name; int system; double ra[18], dec[18], pm[18]; };  // system: 4 Mars, 6 Saturn, 7 Uranus
constexpr MoonTerms kMoonTerms[] = {
    {"phobos", 4, {-1.78428399, 0.02212824, -0.01028251, -0.00475595, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}, {-1.07516537, 0.00668626, -0.0064874, 0.00281576, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}, {1.42421769, -0.02273783, 0.00410711, 0.00631964, -1.143, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}},
    {"deimos", 4, {0.0, 0.0, 0.0, 0.0, 0.0, 3.09217726, 0.22980637, 0.06418655, 0.02533537, 0.00778695, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}, {0.0, 0.0, 0.0, 0.0, 0.0, 1.83936004, 0.1432532, 0.01911409, -0.0148259, 0.0019243, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}, {0.0, 0.0, 0.0, 0.0, 0.0, -2.73954829, -0.39968606, -0.06563259, -0.0291294, 0.0169916, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}},
    {"mimas", 6, {0.0, 0.0, 13.56, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}, {0.0, 0.0, -1.53, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}, {0.0, 0.0, -13.48, 0.0, -44.85, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}},
    {"tethys", 6, {0.0, 0.0, 0.0, 9.66, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}, {0.0, 0.0, 0.0, -1.09, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}, {0.0, 0.0, 0.0, -9.6, 2.23, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}},
    {"rhea", 6, {0.0, 0.0, 0.0, 0.0, 0.0, 3.1, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}, {0.0, 0.0, 0.0, 0.0, 0.0, -0.35, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}, {0.0, 0.0, 0.0, 0.0, 0.0, -3.08, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}},
    {"miranda", 7, {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 4.41, 0.0, 0.0, 0.0, 0.0, 0.0, -0.04, 0.0}, {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 4.25, 0.0, 0.0, 0.0, 0.0, 0.0, -0.02, 0.0}, {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.15, -1.27, 0.0, 0.0, 0.0, 0.0, -0.09, 0.15}},
    {"ariel", 7, {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.29, 0.0, 0.0, 0.0, 0.0, 0.0}, {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.28, 0.0, 0.0, 0.0, 0.0, 0.0}, {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.05, 0.08, 0.0, 0.0, 0.0, 0.0, 0.0}},
    {"umbriel", 7, {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.21, 0.0, 0.0, 0.0, 0.0}, {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.2, 0.0, 0.0, 0.0, 0.0}, {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, -0.09, 0.0, 0.06, 0.0, 0.0, 0.0, 0.0}},
    {"titania", 7, {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.29, 0.0, 0.0, 0.0}, {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.28, 0.0, 0.0, 0.0}, {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.08, 0.0, 0.0, 0.0}},
    {"oberon", 7, {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.16, 0.0, 0.0}, {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.16, 0.0, 0.0}, {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.04, 0.0, 0.0}},
};

inline int find(std::string_view name) {
  for (size_t i = 0; i < kElements.size(); ++i) if (kElements[i].name == name) return int(i);
  return -1;
}

struct Angles { double ra, dec, w; };  // rad

inline Angles angles(int index, const time::Epoch& t) {
  const Elements& e = kElements[size_t(index)];
  const double d = time::diff(t, time::Epoch{0, 0.0}) / 86400.0, T = d / 36525.0;
  double ra = e.ra0 + e.ra1 * T, dec = e.dec0 + e.dec1 * T, w = e.w0 + e.w1 * d + e.w2 * d * d;
  if (e.name == "moon") {
    for (int i = 0; i < 13; ++i) {
      const double th = (kMoonAngles[i][0] + kMoonAngles[i][1] * T) * kDeg;
      ra += kMoonRa[i] * std::sin(th);
      dec += kMoonDec[i] * std::cos(th);
      w += kMoonPm[i] * std::sin(th);
    }
  } else if (e.name == "mars") {
    // the three dominant periodic terms of the IAU 2015 Mars model (kernel: BODY499_NUT_PREC_*), all on slowly precessing angles (0.504 deg/century):
    // together up to 1.6 deg; the remaining terms are < 3e-4 deg
    ra += 0.419057 * std::sin((79.398797 + 0.5042615 * T) * kDeg);
    dec += 1.591274 * std::cos((166.325722 + 0.5042615 * T) * kDeg);
    w += 0.584542 * std::sin((95.391654 + 0.5042615 * T) * kDeg);
  } else if (e.name == "neptune") {
    const double N = (357.85 + 52.316 * T) * kDeg;
    ra += 0.70 * std::sin(N);
    dec += -0.51 * std::cos(N);
    w += -0.48 * std::sin(N);
  } else if (e.name == "triton") {
    const double n7 = (177.85 + 52.316 * T) * kDeg;
    for (int k = 1; k <= 9; ++k) {
      ra += kTritonRa[k - 1] * std::sin(k * n7);
      dec += kTritonDec[k - 1] * std::cos(k * n7);
      w += kTritonPm[k - 1] * std::sin(k * n7);
    }
  } else if (const MoonTerms* m = [&]() -> const MoonTerms* { for (const MoonTerms& x : kMoonTerms) if (x.name == e.name) return &x; return nullptr; }()) {
    const double(*A)[3] = m->system == 4 ? kMarsSysAngles : m->system == 6 ? kSaturnSysAngles : kUranusSysAngles;
    const int n = m->system == 4 ? 26 : m->system == 6 ? 8 : 18;
    for (int k = 0; k < std::min(n, 18); ++k) {
      if (m->ra[k] == 0 && m->dec[k] == 0 && m->pm[k] == 0) continue;
      const double th = (A[k][0] + A[k][1] * T + A[k][2] * T * T) * kDeg;
      ra += m->ra[k] * std::sin(th);
      dec += m->dec[k] * std::cos(th);
      w += m->pm[k] * std::sin(th);
    }
  } else {
    for (const GalileanTerms& g : kGalilean) {
      if (g.name != e.name) continue;
      for (int k = 0; k < 8; ++k) {
        const double th = (kJupiterAngles[k][0] + kJupiterAngles[k][1] * T) * kDeg;
        ra += g.ra[k] * std::sin(th);
        dec += g.dec[k] * std::cos(th);
        w += g.pm[k] * std::sin(th);
      }
    }
  }
  return {ra * kDeg, dec * kDeg, std::remainder(w, 360.0) * kDeg};
}

// body-fixed -> ICRF rotation matrix. NAIF/IAU: v_body = [W]_3 [90-dec]_1 [ra+90]_3 v_icrf with passive (frame) rotations; this returns the transpose.
inline Mat3 body_to_icrf(int index, const time::Epoch& t) {
  const Angles a = angles(index, t);
  const double A = a.ra + M_PI / 2, B = M_PI / 2 - a.dec;
  const double cA = std::cos(A), sA = std::sin(A), cB = std::cos(B), sB = std::sin(B), cW = std::cos(a.w), sW = std::sin(a.w);
  auto mul = [](const Mat3& m, const Mat3& n) {
    const Vec3 nc0{n.r0.x, n.r1.x, n.r2.x}, nc1{n.r0.y, n.r1.y, n.r2.y}, nc2{n.r0.z, n.r1.z, n.r2.z};
    Mat3 r;
    r.r0 = {dot(m.r0, nc0), dot(m.r0, nc1), dot(m.r0, nc2)};
    r.r1 = {dot(m.r1, nc0), dot(m.r1, nc1), dot(m.r1, nc2)};
    r.r2 = {dot(m.r2, nc0), dot(m.r2, nc1), dot(m.r2, nc2)};
    return r;
  };
  const Mat3 Rz_A{{cA, sA, 0}, {-sA, cA, 0}, {0, 0, 1}};
  const Mat3 Rx_B{{1, 0, 0}, {0, cB, sB}, {0, -sB, cB}};
  const Mat3 Rz_W{{cW, sW, 0}, {-sW, cW, 0}, {0, 0, 1}};
  const Mat3 icrf_to_body = mul(mul(Rz_W, Rx_B), Rz_A);
  return {{icrf_to_body.r0.x, icrf_to_body.r1.x, icrf_to_body.r2.x},
          {icrf_to_body.r0.y, icrf_to_body.r1.y, icrf_to_body.r2.y},
          {icrf_to_body.r0.z, icrf_to_body.r1.z, icrf_to_body.r2.z}};
}

struct SubPoint { double lon_east, lat; };  // rad, planetocentric, body-fixed

// body-fixed longitude (east positive) and latitude of the direction `dir_icrf` (from the body towards a point)
inline SubPoint sub_point(const Mat3& body_to_icrf, Vec3 dir_icrf) {
  const Vec3 b = normalize(body_to_icrf.apply_transpose(dir_icrf));
  return {std::atan2(b.y, b.x), std::asin(std::clamp(b.z, -1.0, 1.0))};
}

}  // namespace ohop::orient
