#pragma once
// Near-Earth satellites (ISS, Hubble): TLE parser + WGS-72 SGP4 propagator + zero-drag J2-secular fallback outside +/-14 days of TLE epoch.
// Pure C++20, zero external dependencies. Coordinates returned by state_geocentric() are Earth-centred J2000/ICRF (m, m/s); state_barycentric()
// adds Earth's barycentric state so markers and orbits match the planets in Scene / Overlay.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include "bodies.hpp"
#include "kepler.hpp"
#include "timebase.hpp"

namespace ohop::satellites {

struct Info {
  std::string_view key, name, agency;
  int norad_id;
  int launch_year, launch_month, launch_day;
};

inline const std::array<Info, 2>& catalogue() {
  static const std::array<Info, 2> c = {{
      {"iss", "International Space Station", "NASA / Roscosmos / ESA / JAXA / CSA", 25544, 1998, 11, 20},
      {"hubble", "Hubble Space Telescope", "NASA / ESA", 20580, 1990, 4, 24},
  }};
  return c;
}

// index of a satellite in catalogue() by its key ("iss", "hubble"), -1 if unknown
inline int find(std::string_view key) {
  const auto& c = catalogue();
  for (size_t i = 0; i < c.size(); ++i)
    if (c[i].key == key) return int(i);
  return -1;
}

struct Tle {
  int norad_id = 0;
  time::Epoch epoch{};
  double bstar = 0;     // 1 / Earth-radii
  double inclo = 0;     // rad
  double nodeo = 0;     // rad (RAAN)
  double ecco = 0;      // dimensionless
  double argpo = 0;     // rad
  double mo = 0;        // rad
  double no_kozai = 0;  // rad / min
  bool valid = false;
};

namespace detail {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;
constexpr double kDeg2Rad = kPi / 180.0;
constexpr double kMinPerDay = 1440.0;
// WGS-72 constants used by standard SGP4
constexpr double kMuKm3S2 = 398600.8;
constexpr double kRadiusEarthKm = 6378.135;
constexpr double kJ2 = 0.001082616;
constexpr double kJ3 = -0.00000253881;
constexpr double kJ4 = -0.00000165597;
constexpr double kJ3oJ2 = kJ3 / kJ2;

inline double parse_fixed_double(std::string_view s) {
  std::string tmp(s);
  return std::strtod(tmp.c_str(), nullptr);
}

inline int parse_fixed_int(std::string_view s) {
  std::string tmp(s);
  return std::atoi(tmp.c_str());
}

// Parse TLE assumed-decimal exponential field, e.g. " 14046-3" -> +0.14046e-3, "-12345-4" -> -0.12345e-4
inline double parse_tle_exp(std::string_view s) {
  while (!s.empty() && s.front() == ' ') s.remove_prefix(1);
  while (!s.empty() && s.back() == ' ') s.remove_suffix(1);
  if (s.empty()) return 0.0;
  double sign = 1.0;
  if (s.front() == '-') { sign = -1.0; s.remove_prefix(1); }
  else if (s.front() == '+') { s.remove_prefix(1); }
  size_t exp_pos = std::string_view::npos;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '+' || s[i] == '-') { exp_pos = i; break; }
  }
  if (exp_pos == std::string_view::npos) {
    return sign * parse_fixed_double("0." + std::string(s));
  }
  const double mant = parse_fixed_double("0." + std::string(s.substr(0, exp_pos)));
  const int exp = parse_fixed_int(s.substr(exp_pos));
  return sign * mant * std::pow(10.0, exp);
}

inline Vec3 rot_z(Vec3 v, double a) {
  const double c = std::cos(a), s = std::sin(a);
  return {v.x * c - v.y * s, v.x * s + v.y * c, v.z};
}

inline Vec3 rot_y(Vec3 v, double a) {
  const double c = std::cos(a), s = std::sin(a);
  return {v.x * c + v.z * s, v.y, -v.x * s + v.z * c};
}

}  // namespace detail

inline bool parse_tle_lines(std::string_view l1, std::string_view l2, Tle& out) {
  while (!l1.empty() && (l1.back() == '\r' || l1.back() == '\n' || l1.back() == ' ')) l1.remove_suffix(1);
  while (!l2.empty() && (l2.back() == '\r' || l2.back() == '\n' || l2.back() == ' ')) l2.remove_suffix(1);
  if (l1.size() < 68 || l2.size() < 68 || l1[0] != '1' || l2[0] != '2') return false;
  const int id1 = detail::parse_fixed_int(l1.substr(2, 5));
  const int id2 = detail::parse_fixed_int(l2.substr(2, 5));
  if (id1 <= 0 || id1 != id2) return false;

  const int yy = detail::parse_fixed_int(l1.substr(18, 2));
  const int year = (yy >= 57) ? (1900 + yy) : (2000 + yy);
  const double doy = detail::parse_fixed_double(l1.substr(20, 12));
  if (doy < 1.0 || doy > 367.0) return false;

  const time::Epoch jan1 = time::from_calendar(year, 1, 1, 0, 0, 0.0);
  Tle t;
  t.norad_id = id1;
  t.epoch = time::advance(jan1, (doy - 1.0) * 86400.0);
  t.bstar = detail::parse_tle_exp(l1.substr(53, 8));
  t.inclo = detail::parse_fixed_double(l2.substr(8, 8)) * detail::kDeg2Rad;
  t.nodeo = detail::parse_fixed_double(l2.substr(17, 8)) * detail::kDeg2Rad;
  t.ecco = detail::parse_fixed_double("0." + std::string(l2.substr(26, 7)));
  t.argpo = detail::parse_fixed_double(l2.substr(34, 8)) * detail::kDeg2Rad;
  t.mo = detail::parse_fixed_double(l2.substr(43, 8)) * detail::kDeg2Rad;
  const double rev_day = detail::parse_fixed_double(l2.substr(52, 11));
  if (rev_day <= 0.0 || t.ecco < 0.0 || t.ecco >= 1.0) return false;
  t.no_kozai = rev_day * detail::kTwoPi / detail::kMinPerDay;
  t.valid = true;
  out = t;
  return true;
}

// Rotate TEME / Mean-of-Date coordinates to J2000/ICRF using IAU-76 equatorial precession.
inline Vec3 teme_to_j2000(const time::Epoch& t, Vec3 v) {
  const double T = t.seconds() / (36525.0 * 86400.0);
  const double arcsec2rad = detail::kPi / (180.0 * 3600.0);
  const double zeta = (2306.2181 * T + 0.30188 * T * T + 0.017998 * T * T * T) * arcsec2rad;
  const double z = (2306.2181 * T + 1.09468 * T * T + 0.018203 * T * T * T) * arcsec2rad;
  const double theta = (2004.3109 * T - 0.42665 * T * T - 0.041833 * T * T * T) * arcsec2rad;
  // P = R3(-z) R2(+theta) R3(-zeta) => P^T = rot_z(-zeta) * rot_y(+theta) * rot_z(-z) in active vector notation
  return detail::rot_z(detail::rot_y(detail::rot_z(v, -z), theta), -zeta);
}

// WGS-72 near-Earth SGP4 propagator (period < 225 min). Outputs TEME position (m) and velocity (m/s).
inline bool propagate_sgp4(const Tle& tle, double tsince_min, Vec3& r_teme_m, Vec3& v_teme_ms) {
  if (!tle.valid || tle.no_kozai <= 0.0) return false;
  using namespace detail;
  const double xke = 60.0 / std::sqrt(kRadiusEarthKm * kRadiusEarthKm * kRadiusEarthKm / kMuKm3S2);
  const double vkmpersec = kRadiusEarthKm * xke / 60.0;
  const double qzms2t = std::pow((120.0 - 78.0) / kRadiusEarthKm, 4);
  const double ss = 78.0 / kRadiusEarthKm + 1.0;

  // Recover Brouwer mean motion (xnodp) and semi-major axis (aodp) from Kozai mean motion
  const double a1 = std::pow(xke / tle.no_kozai, 2.0 / 3.0);
  const double cosio = std::cos(tle.inclo);
  const double sinio = std::sin(tle.inclo);
  const double theta2 = cosio * cosio;
  const double x3thm1 = 3.0 * theta2 - 1.0;
  const double eosq = tle.ecco * tle.ecco;
  const double betao2 = 1.0 - eosq;
  const double betao = std::sqrt(betao2);
  const double d1 = 0.75 * kJ2 * x3thm1 / (betao * betao2);
  const double del1 = d1 / (a1 * a1);
  const double ao = a1 * (1.0 - del1 * (1.0 / 3.0 + del1 * (1.0 + 134.0 / 81.0 * del1)));
  const double delo = d1 / (ao * ao);
  const double xnodp = tle.no_kozai / (1.0 + delo);
  const double aodp = ao / (1.0 - delo);

  const double perigee = (aodp * (1.0 - tle.ecco) - 1.0) * kRadiusEarthKm;
  if (perigee <= 0.0) return false;

  // SGP4 atmospheric density parameter s4 & qzms24
  double s4 = ss;
  double qzms24 = qzms2t;
  if (perigee < 156.0) {
    s4 = perigee - 78.0;
    if (perigee < 98.0) s4 = 20.0;
    qzms24 = std::pow((120.0 - s4) / kRadiusEarthKm, 4);
    s4 = s4 / kRadiusEarthKm + 1.0;
  }

  const double pinvsq = 1.0 / (aodp * aodp * betao2 * betao2);
  const double tsi = 1.0 / (aodp - s4);
  const double eta = aodp * tle.ecco * tsi;
  const double etasq = eta * eta;
  const double eeta = tle.ecco * eta;
  const double psisq = std::abs(1.0 - etasq);
  const double coef = qzms24 * std::pow(tsi, 4);
  const double coef1 = coef / std::pow(psisq, 3.5);
  const double cc2 = coef1 * xnodp * (aodp * (1.0 + 1.5 * etasq + eeta * (4.0 + etasq)) +
                     0.375 * kJ2 * tsi / psisq * x3thm1 * (8.0 + 3.0 * etasq * (8.0 + etasq)));
  const double cc1 = tle.bstar * cc2;
  const double cc3 = (tle.ecco > 1.0e-4) ? (-2.0 * coef * tsi * kJ3oJ2 * xnodp * sinio / tle.ecco) : 0.0;
  const double x1mth2 = 1.0 - theta2;
  const double cc4 = 2.0 * xnodp * coef1 * aodp * betao2 *
                     (eta * (2.0 + 0.5 * etasq) + tle.ecco * (0.5 + 2.0 * etasq) -
                      kJ2 * tsi / (aodp * psisq) *
                      (-3.0 * x3thm1 * (1.0 - 2.0 * eeta + etasq * (1.5 - 0.5 * eeta)) +
                       0.75 * x1mth2 * (2.0 * etasq - eeta * (1.0 + etasq)) * std::cos(2.0 * tle.argpo)));
  const double cc5 = 2.0 * coef1 * aodp * betao2 * (1.0 + 2.75 * (etasq + eeta) + eeta * etasq);

  const double theta4 = theta2 * theta2;
  const double temp1 = 1.5 * kJ2 * pinvsq * xnodp;
  const double temp2 = 0.5 * temp1 * kJ2 * pinvsq;
  const double temp3 = -0.46875 * kJ4 * pinvsq * pinvsq * xnodp;
  const double xmdot = xnodp + 0.5 * temp1 * betao * x3thm1 +
                       0.0625 * temp2 * betao * (13.0 - 78.0 * theta2 + 137.0 * theta4);
  const double x1m5th = 1.0 - 5.0 * theta2;
  const double omgdot = -0.5 * temp1 * x1m5th + 0.0625 * temp2 * (7.0 - 114.0 * theta2 + 395.0 * theta4) +
                        temp3 * (3.0 - 36.0 * theta2 + 49.0 * theta4);
  const double xhdot1 = -temp1 * cosio;
  const double xnodot = xhdot1 + (0.5 * temp2 * (4.0 - 19.0 * theta2) + 2.0 * temp3 * (3.0 - 7.0 * theta2)) * cosio;
  const double omgcof = tle.bstar * cc3 * std::cos(tle.argpo);
  const double xmcof = (tle.ecco > 1.0e-4 && std::abs(eeta) > 1.0e-12) ? (-2.0 / 3.0 * coef * tle.bstar / eeta) : 0.0;
  const double xnodcf = 3.5 * betao2 * xhdot1 * cc1;
  const double t2cof = 1.5 * cc1;
  const double xlcof = std::abs(1.0 + cosio) > 1.5e-12
                           ? (-0.25 * kJ3oJ2 * sinio * (3.0 + 5.0 * cosio) / (1.0 + cosio))
                           : (-0.25 * kJ3oJ2 * sinio * (3.0 + 5.0 * cosio) / 1.5e-12);
  const double aycof = -0.5 * kJ3oJ2 * sinio;
  const double delmo = std::pow(1.0 + eta * std::cos(tle.mo), 3);
  const double sinmao = std::sin(tle.mo);
  const double x7thm1 = 7.0 * theta2 - 1.0;

  const bool simple = (aodp * (1.0 - tle.ecco)) < (220.0 / kRadiusEarthKm + 1.0);
  double d2 = 0.0, d3 = 0.0, d4 = 0.0, t3cof = 0.0, t4cof = 0.0, t5cof = 0.0;
  if (!simple) {
    const double cc1sq = cc1 * cc1;
    d2 = 4.0 * aodp * tsi * cc1sq;
    const double temp = d2 * tsi * cc1 / 3.0;
    d3 = (17.0 * aodp + s4) * temp;
    d4 = 0.5 * temp * aodp * tsi * (221.0 * aodp + 31.0 * s4) * cc1;
    t3cof = d2 + 2.0 * cc1sq;
    t4cof = 0.25 * (3.0 * d3 + cc1 * (12.0 * d2 + 10.0 * cc1sq));
    t5cof = 0.2 * (3.0 * d4 + 12.0 * cc1 * d3 + 6.0 * d2 * d2 + 15.0 * cc1sq * (2.0 * d2 + cc1sq));
  }

  // Update for secular gravity and atmospheric drag
  const double xmdf = tle.mo + xmdot * tsince_min;
  const double omgadf = tle.argpo + omgdot * tsince_min;
  const double xnoddf = tle.nodeo + xnodot * tsince_min;
  double omega = omgadf;
  double xmp = xmdf;
  const double t2 = tsince_min * tsince_min;
  const double xnode = xnoddf + xnodcf * t2;
  double tempa = 1.0 - cc1 * tsince_min;
  double tempe = tle.bstar * cc4 * tsince_min;
  double templ = t2cof * t2;

  if (!simple) {
    const double delomg = omgcof * tsince_min;
    const double delm = (tle.ecco > 1.0e-4) ? xmcof * (std::pow(1.0 + eta * std::cos(xmdf), 3) - delmo) : 0.0;
    const double temp = delomg + delm;
    xmp = xmdf + temp;
    omega = omgadf - temp;
    const double t3 = t2 * tsince_min;
    const double t4 = t3 * tsince_min;
    tempa = tempa - d2 * t2 - d3 * t3 - d4 * t4;
    tempe = tempe + tle.bstar * cc5 * (std::sin(xmp) - sinmao);
    templ = templ + t3cof * t3 + t4 * (t4cof + tsince_min * t5cof);
  }

  const double a = aodp * tempa * tempa;
  double e = tle.ecco - tempe;
  if (a <= 0.0 || e >= 1.0) return false;
  if (e < 1.0e-6) e = 1.0e-6;
  const double xl = xmp + omega + xnode + xnodp * templ;
  const double beta = std::sqrt(1.0 - e * e);
  const double xn = xke / std::pow(a, 1.5);

  // Long-period periodic terms
  const double axn = e * std::cos(omega);
  const double temp = 1.0 / (a * beta * beta);
  const double xll = temp * xlcof * axn;
  const double aynl = temp * aycof;
  const double xlt = xl + xll;
  const double ayn = e * std::sin(omega) + aynl;

  // Solve Kepler's equation for (E + omega)
  const double capu = std::fmod(xlt - xnode, kTwoPi);
  double eo1 = capu;
  double sineo1 = 0.0, coseo1 = 1.0;
  for (int it = 0; it < 10; ++it) {
    sineo1 = std::sin(eo1);
    coseo1 = std::cos(eo1);
    const double denom = 1.0 - coseo1 * axn - sineo1 * ayn;
    double d_eo = (capu - ayn * coseo1 + axn * sineo1 - eo1) / denom;
    if (std::abs(d_eo) > 0.95) d_eo = (d_eo > 0.0) ? 0.95 : -0.95;
    eo1 += d_eo;
    if (std::abs(d_eo) < 1.0e-12) break;
  }

  // Short-period preliminary quantities
  const double ecose = axn * coseo1 + ayn * sineo1;
  const double esine = axn * sineo1 - ayn * coseo1;
  const double el2 = axn * axn + ayn * ayn;
  const double pl = a * (1.0 - el2);
  if (pl < 0.0) return false;

  const double r = a * (1.0 - ecose);
  const double rdot = std::sqrt(a) * esine / r;
  const double rfdot = std::sqrt(pl) / r;
  const double temp_r = a / r;
  const double betal = std::sqrt(1.0 - el2);
  const double temp_b = esine / (1.0 + betal);
  const double cosu = temp_r * (coseo1 - axn + ayn * temp_b);
  const double sinu = temp_r * (sineo1 - ayn - axn * temp_b);
  const double u = std::atan2(sinu, cosu);
  const double sin2u = 2.0 * sinu * cosu;
  const double cos2u = 2.0 * cosu * cosu - 1.0;
  const double temp_pl = 1.0 / pl;
  const double temp1_pl = 0.5 * kJ2 * temp_pl;
  const double temp2_pl = temp1_pl * temp_pl;

  // Short-period periodics
  const double rk = r * (1.0 - 1.5 * temp2_pl * betal * x3thm1) + 0.5 * temp1_pl * x1mth2 * cos2u;
  const double uk = u - 0.25 * temp2_pl * x7thm1 * sin2u;
  const double xnodek = xnode + 1.5 * temp2_pl * cosio * sin2u;
  const double xinck = tle.inclo + 1.5 * temp2_pl * cosio * sinio * cos2u;
  const double rdotk = rdot - (xn / xke) * temp1_pl * x1mth2 * sin2u;
  const double rfdotk = rfdot + (xn / xke) * temp1_pl * (x1mth2 * cos2u + 1.5 * x3thm1);

  if (rk < 1.0) return false;  // decayed

  // Orientation vectors
  const double sinuk = std::sin(uk), cosuk = std::cos(uk);
  const double sinik = std::sin(xinck), cosik = std::cos(xinck);
  const double sinnok = std::sin(xnodek), cosnok = std::cos(xnodek);
  const double xmx = -sinnok * cosik, xmy = cosnok * cosik;
  const double ux = xmx * sinuk + cosnok * cosuk;
  const double uy = xmy * sinuk + sinnok * cosuk;
  const double uz = sinik * sinuk;
  const double vx = xmx * cosuk - cosnok * sinuk;
  const double vy = xmy * cosuk - sinnok * sinuk;
  const double vz = sinik * cosuk;

  // Position (km -> m) and velocity (km/s -> m/s)
  r_teme_m = {rk * kRadiusEarthKm * 1000.0 * ux, rk * kRadiusEarthKm * 1000.0 * uy, rk * kRadiusEarthKm * 1000.0 * uz};
  v_teme_ms = {(rdotk * ux + rfdotk * vx) * vkmpersec * 1000.0,
               (rdotk * uy + rfdotk * vy) * vkmpersec * 1000.0,
               (rdotk * uz + rfdotk * vz) * vkmpersec * 1000.0};
  return true;
}

// Zero-drag J2-secular analytic fallback when |t - tle.epoch| > 14 days so LEO craft stay on a stable precessing orbit instead of decaying.
inline bool propagate_j2_fallback(const Tle& tle, double dt_sec, Vec3& r_teme_m, Vec3& v_teme_ms) {
  if (!tle.valid || tle.no_kozai <= 0.0) return false;
  using namespace detail;
  const double n_rad_s = tle.no_kozai / 60.0;
  const double mu_m3_s2 = kMuKm3S2 * 1.0e9;
  const double re_m = kRadiusEarthKm * 1000.0;
  const double a_m = std::cbrt(mu_m3_s2 / (n_rad_s * n_rad_s));
  const double e = tle.ecco;
  const double p_m = a_m * (1.0 - e * e);
  const double cosio = std::cos(tle.inclo), sinio = std::sin(tle.inclo);
  const double fac = kJ2 * (re_m / p_m) * (re_m / p_m);
  const double d_raan = -1.5 * n_rad_s * fac * cosio;
  const double d_argp = 0.75 * n_rad_s * fac * (5.0 * cosio * cosio - 1.0);

  const double raan = tle.nodeo + d_raan * dt_sec;
  const double argp = tle.argpo + d_argp * dt_sec;
  const double M = std::fmod(tle.mo + n_rad_s * dt_sec, kTwoPi);

  double E = M;
  for (int it = 0; it < 12; ++it) {
    const double dE = (M - (E - e * std::sin(E))) / (1.0 - e * std::cos(E));
    E += dE;
    if (std::abs(dE) < 1e-12) break;
  }
  const double cosE = std::cos(E), sinE = std::sin(E);
  const double beta = std::sqrt(1.0 - e * e);
  const double r_m = a_m * (1.0 - e * cosE);
  const double xp = a_m * (cosE - e), yp = a_m * beta * sinE;
  const double v_scale = std::sqrt(mu_m3_s2 * a_m) / r_m;
  const double vxp = -v_scale * sinE, vyp = v_scale * beta * cosE;

  const double cw = std::cos(argp), sw = std::sin(argp);
  const double co = std::cos(raan), so = std::sin(raan);
  const Vec3 P{co * cw - so * sw * cosio, so * cw + co * sw * cosio, sw * sinio};
  const Vec3 Q{-co * sw - so * cw * cosio, -so * sw + co * cw * cosio, cw * sinio};
  r_teme_m = xp * P + yp * Q;
  v_teme_ms = vxp * P + vyp * Q;
  return true;
}

class Satellites {
 public:
  Satellites() { load_bundled(); }

  void load_bundled() {
    // Fresh CelesTrak GP TLEs (2026-12-09) bundled as deterministic offline defaults
    parse_tle_lines("1 25544U 98067A   26343.45425970  .00007517  00000+0  14046-3 0  9991",
                    "2 25544  51.6297 152.6799 0007265 111.3594 248.8170 15.49804472598922", tles_[0]);
    parse_tle_lines("1 20580U 90037B   26343.09162096  .00006860  00000+0  20448-3 0  9995",
                    "2 20580  28.4749 323.5450 0001773 292.4776  67.5633 15.32566167815419", tles_[1]);
  }

  bool load_file(const std::string& path) {
    std::ifstream f(path);
    if (!f) return false;
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(f, line)) {
      while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
      if (!line.empty()) lines.push_back(std::move(line));
    }
    int updated = 0;
    const auto& cat = catalogue();
    for (size_t i = 0; i + 1 < lines.size(); ++i) {
      if (lines[i].size() < 68 || lines[i][0] != '1') continue;
      if (lines[i + 1].size() < 68 || lines[i + 1][0] != '2') continue;
      Tle parsed;
      if (!parse_tle_lines(lines[i], lines[i + 1], parsed)) continue;
      for (size_t k = 0; k < cat.size(); ++k) {
        if (parsed.norad_id == cat[k].norad_id) {
          tles_[k] = parsed;
          ++updated;
        }
      }
    }
    return updated > 0;
  }

  time::Epoch launch_epoch(int idx) const {
    const Info& info = catalogue()[size_t(idx)];
    return time::from_calendar(info.launch_year, info.launch_month, info.launch_day, 0, 0, 0.0);
  }

  time::Epoch tle_epoch(int idx) const { return tles_[size_t(idx)].epoch; }

  double period_seconds(int idx) const {
    const double no = tles_[size_t(idx)].no_kozai;
    return no > 0.0 ? detail::kTwoPi / (no / 60.0) : 5400.0;
  }

  // Earth-centred J2000 state (m, m/s); false before launch date. Sets *approximate when > 14 days from TLE epoch.
  bool state_geocentric(int idx, const time::Epoch& t, kepler::State& out, bool* approximate = nullptr) const {
    if (idx < 0 || idx >= int(catalogue().size())) return false;
    const Tle& tle = tles_[size_t(idx)];
    if (!tle.valid) return false;
    if (time::diff(t, launch_epoch(idx)) < 0.0) return false;
    const double dt_sec = time::diff(t, tle.epoch);
    Vec3 r_teme, v_teme;
    bool approx = std::abs(dt_sec) > 14.0 * 86400.0;
    bool ok = false;
    if (!approx) {
      ok = propagate_sgp4(tle, dt_sec / 60.0, r_teme, v_teme);
      if (!ok) approx = true;
    }
    if (approx) ok = propagate_j2_fallback(tle, dt_sec, r_teme, v_teme);
    if (!ok) return false;
    out.r = teme_to_j2000(t, r_teme);
    out.v = teme_to_j2000(t, v_teme);
    if (approximate) *approximate = approx;
    return true;
  }

  bool state_barycentric(int idx, const time::Epoch& t, kepler::State& out, bool* approximate = nullptr) const {
    if (!state_geocentric(idx, t, out, approximate)) return false;
    const int earth = bodies::find("earth");
    const kepler::State e = bodies::state(earth, t);
    out.r = out.r + e.r;
    out.v = out.v + e.v;
    return true;
  }

 private:
  std::array<Tle, 2> tles_{};
};

inline const Satellites*& active_slot() {
  static const Satellites* s = nullptr;
  return s;
}
inline const Satellites* active() { return active_slot(); }
inline void set_active(const Satellites* s) { active_slot() = s; }

}  // namespace ohop::satellites
