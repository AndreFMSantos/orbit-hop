#pragma once
// Time as an integer number of seconds plus a double fraction, counted from J2000 (2000-01-01 12:00:00 in the scale of the caller:
// TDB for the ephemeris). A single double holds ~1.2e-7 s of resolution at 2026 (8.5e8 s), which is metres of position error at the
// speeds of the later phases; the split keeps the fraction exact to 1e-16 s. The proleptic Gregorian calendar is used, no leap seconds:
// a calendar date is interpreted as a date in the epoch's own scale (documented in notes/physics/02-on-rails.md).
#include <cmath>
#include <cstdint>

namespace ohop::time {

struct Epoch {
  int64_t sec = 0;     // whole seconds since J2000
  double frac = 0;     // [0, 1)
  double seconds() const { return double(sec) + frac; }  // lossy for large |sec|; for display and coarse use only
};

struct Calendar { int year, month, day, hour, minute; double second; };

// Howard Hinnant's days_from_civil: days since 1970-01-01 of a proleptic Gregorian date
constexpr int64_t days_from_civil(int64_t y, int m, int d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const int64_t yoe = y - era * 400;
  const int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

constexpr void civil_from_days(int64_t z, int& y, int& m, int& d) {
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const int64_t doe = z - era * 146097;
  const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const int64_t mp = (5 * doy + 2) / 153;
  d = int(doy - (153 * mp + 2) / 5 + 1);
  m = int(mp < 10 ? mp + 3 : mp - 9);
  y = int(yoe + era * 400 + (m <= 2));
}

constexpr int64_t kJ2000DaysFromUnix = 10957;  // 2000-01-01 is 10957 days after 1970-01-01; J2000 is 12 h later

inline Epoch normalised(int64_t sec, double frac) {
  const double fl = std::floor(frac);
  return {sec + int64_t(fl), frac - fl};
}

inline Epoch from_calendar(int y, int mo, int d, int h, int mi, double s) {
  const int64_t days = days_from_civil(y, mo, d) - kJ2000DaysFromUnix;
  const double whole = std::floor(s);
  return normalised(days * 86400 + int64_t(h) * 3600 + int64_t(mi) * 60 - 43200 + int64_t(whole), s - whole);
}

inline Calendar to_calendar(const Epoch& e) {
  const int64_t t = e.sec + 43200;  // seconds since 2000-01-01 00:00
  int64_t days = t / 86400, rem = t % 86400;
  if (rem < 0) { rem += 86400; --days; }
  Calendar c{};
  civil_from_days(days + kJ2000DaysFromUnix, c.year, c.month, c.day);
  c.hour = int(rem / 3600);
  c.minute = int(rem % 3600 / 60);
  c.second = double(rem % 60) + e.frac;
  return c;
}

inline Epoch advance(const Epoch& e, double dt) {
  const double whole = std::floor(dt);
  return normalised(e.sec + int64_t(whole), e.frac + (dt - whole));
}

// a - b in seconds, exact for the whole-second part
inline double diff(const Epoch& a, const Epoch& b) { return double(a.sec - b.sec) + (a.frac - b.frac); }

}  // namespace ohop::time
