#pragma once
// Reader and evaluator for the baked Chebyshev ephemeris (tools/bake_ephemeris.py, file layout described there).
// States are relative to the series' centre (the solar-system barycentre or a planet), ICRF axes, SI units on output.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include "kepler.hpp"
#include "timebase.hpp"

namespace ohop::eph {

struct Series {
  std::string name;
  int center = -1;       // index of another series in this file, -1 = barycentre
  double seg_s = 0;      // segment length, s
  int64_t t0 = 0;        // start, s past J2000 (TDB)
  uint32_t nseg = 0, ncoef = 0;
  std::vector<double> coef;  // nseg x 3 x ncoef, km
};

class Ephemeris {
 public:
  bool load(const std::string& path, std::string* err = nullptr) {
    std::ifstream f(path, std::ios::binary);
    auto fail = [&](const char* m) { if (err) *err = std::string(m) + ": " + path; return false; };
    if (!f) return fail("cannot open ephemeris");
    char magic[4];
    uint32_t n = 0;
    f.read(magic, 4);
    f.read(reinterpret_cast<char*>(&n), 4);
    if (!f || std::memcmp(magic, "OBE1", 4) != 0 || n == 0 || n > 1000) return fail("not an OBE1 file");
    series_.assign(n, Series{});
    for (Series& s : series_) {
      char name[16];
      int32_t center;
      f.read(name, 16);
      f.read(reinterpret_cast<char*>(&center), 4);
      f.read(reinterpret_cast<char*>(&s.seg_s), 8);
      f.read(reinterpret_cast<char*>(&s.t0), 8);
      f.read(reinterpret_cast<char*>(&s.nseg), 4);
      f.read(reinterpret_cast<char*>(&s.ncoef), 4);
      if (!f || s.nseg == 0 || s.nseg > 10'000'000 || s.ncoef == 0 || s.ncoef > 64) return fail("corrupt header");
      s.name = std::string(name, strnlen(name, 16));
      s.center = center;
      s.coef.resize(size_t(s.nseg) * 3 * s.ncoef);
      f.read(reinterpret_cast<char*>(s.coef.data()), std::streamsize(s.coef.size() * 8));
      if (!f) return fail("truncated file");
    }
    return true;
  }

  size_t size() const { return series_.size(); }
  const Series& series(size_t i) const { return series_[i]; }
  int index(std::string_view name) const {
    for (size_t i = 0; i < series_.size(); ++i) if (series_[i].name == name) return int(i);
    return -1;
  }

  // validity range shared by all series, as epochs
  // (segment lengths differ, so each series overshoots the baked span by a different amount: the shared range is the intersection)
  time::Epoch begin() const {
    int64_t t = series_[0].t0;
    for (const Series& s : series_) t = std::max(t, s.t0);
    return {t, 0.0};
  }
  time::Epoch end() const {
    int64_t t = INT64_MAX;
    for (const Series& s : series_) t = std::min(t, s.t0 + int64_t(double(s.nseg) * s.seg_s));
    return {t, 0.0};
  }
  bool covers(const time::Epoch& e) const { return time::diff(e, begin()) >= 0 && time::diff(end(), e) >= 0; }

  // state of series i relative to its centre, m and m/s; false if e is outside the baked span (never extrapolates)
  bool state_rel(int i, const time::Epoch& e, kepler::State& out) const {
    const Series& s = series_[size_t(i)];
    const double dt = double(e.sec - s.t0) + e.frac;
    if (dt < 0 || dt > double(s.nseg) * s.seg_s) return false;
    uint32_t k = uint32_t(dt / s.seg_s);
    if (k >= s.nseg) k = s.nseg - 1;
    const double x = 2.0 * (dt - double(k) * s.seg_s) / s.seg_s - 1.0;
    const double* c = &s.coef[size_t(k) * 3 * s.ncoef];
    double p[3], d[3];
    for (int ax = 0; ax < 3; ++ax) {
      // T_n(x) and T_n'(x) = n U_{n-1}(x) by recurrence
      double Tm = 1, T = x, Um = 0, U = 1;  // T_0, T_1 ; U_{-1}, U_0
      double sum = c[ax * s.ncoef] * 1.0, dsum = 0;
      if (s.ncoef > 1) { sum += c[ax * s.ncoef + 1] * x; dsum += c[ax * s.ncoef + 1]; }
      for (uint32_t n = 2; n < s.ncoef; ++n) {
        const double Tn = 2 * x * T - Tm;
        const double Un = 2 * x * U - Um;   // U_{n-1}
        sum += c[ax * s.ncoef + n] * Tn;
        dsum += c[ax * s.ncoef + n] * double(n) * Un;
        Tm = T; T = Tn; Um = U; U = Un;
      }
      p[ax] = sum * 1000.0;
      d[ax] = dsum * (2.0 / s.seg_s) * 1000.0;
    }
    out = {{p[0], p[1], p[2]}, {d[0], d[1], d[2]}};
    return true;
  }

  // barycentric state (follows the centre chain)
  bool state(int i, const time::Epoch& e, kepler::State& out) const {
    if (!state_rel(i, e, out)) return false;
    for (int c = series_[size_t(i)].center; c >= 0; c = series_[size_t(c)].center) {
      kepler::State cs;
      if (!state_rel(c, e, cs)) return false;
      out = {out.r + cs.r, out.v + cs.v};
    }
    return true;
  }

 private:
  std::vector<Series> series_;
};

}  // namespace ohop::eph
