#pragma once
// Deep-space probes (v2): states from data/ephemeris/probes.obe (tools/bake_ephemeris.py bake_probes). The file is an ordinary OBE1 file in which a
// probe has SEVERAL series (short segments after launch, long ones in cruise); where they overlap, the one with the shortest segments answers.
// Flybys are separate series named "<key>:<body index>", relative to that planet: Horizons' probe tracks were reconstructed against older planet
// ephemerides (Voyager 2 would miss Neptune by 4000 km), so near a planet the probe is placed from OUR planet position, fading into the
// barycentric track between kNear and kFar from the middle of the window. Probes are not catalogue bodies: no gravity, no surface, not in the shader.
#include <algorithm>
#include <array>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ephemeris.hpp"

namespace ohop::probes {

struct Info { std::string_view key, name, agency; };

inline const std::array<Info, 5>& catalogue() {
  static const std::array<Info, 5> c = {{{"voyager1", "Voyager 1", "NASA / JPL"}, {"voyager2", "Voyager 2", "NASA / JPL"}, {"newhorizons", "New Horizons", "NASA / JHU APL"},
                                         {"parker", "Parker Solar Probe", "NASA / JHU APL"}, {"jwst", "James Webb Space Telescope", "NASA / ESA / CSA"}}};
  return c;
}

constexpr double kNear = 5 * 86400.0, kFar = 30 * 86400.0;  // s from the middle of a flyby window: fully planet-relative / fully barycentric

class Probes {
 public:
  bool load(const std::string& path, std::string* err = nullptr) {
    if (!file_.load(path, err)) { loaded_ = false; return false; }
    loaded_ = true;
    return true;
  }
  bool loaded() const { return loaded_; }

  // The ephemeris that places the planets at flybys (not owned); without it the barycentric track is used alone
  void set_planets(const eph::Ephemeris* e) { planets_ = e; }

  // barycentric state of probe p at t, m and m/s; false outside its data (never extrapolates)
  bool state(int p, const time::Epoch& t, kepler::State& out) const {
    if (!loaded_) return false;
    const std::string_view key = catalogue()[size_t(p)].key;
    int base = -1, near = -1;
    for (size_t i = 0; i < file_.size(); ++i) {
      const eph::Series& s = file_.series(i);
      const bool flyby = is_flyby(s.name, key);
      if (!flyby && s.name != key) continue;
      int& best = flyby ? near : base;
      if (best >= 0 && s.seg_s >= file_.series(size_t(best)).seg_s) continue;
      const double dt = double(t.sec - s.t0) + t.frac;
      if (dt >= 0 && dt <= double(s.nseg) * s.seg_s) best = int(i);
    }
    if (base < 0 || !file_.state_rel(base, t, out)) return false;
    if (near >= 0 && planets_) blend(near, key, t, out);
    return true;
  }

  // [from, to] in seconds past J2000 of the flyby windows of probe p (for drawing its path finely there)
  std::vector<std::pair<double, double>> flyby_windows(int p) const {
    std::vector<std::pair<double, double>> out;
    for (size_t i = 0; loaded_ && i < file_.size(); ++i) {
      const eph::Series& s = file_.series(i);
      if (is_flyby(s.name, catalogue()[size_t(p)].key)) out.push_back({double(s.t0), double(s.t0) + double(s.nseg) * s.seg_s});
    }
    return out;
  }

  // first and last instant with data; {0, 0} for both if there is none
  time::Epoch first(int p) const { return span(p).first; }
  time::Epoch last(int p) const { return span(p).second; }

 private:
  std::pair<time::Epoch, time::Epoch> span(int p) const {
    bool any = false;
    int64_t lo = 0, hi = 0;
    for (size_t i = 0; loaded_ && i < file_.size(); ++i) {
      const eph::Series& s = file_.series(i);
      if (s.name != catalogue()[size_t(p)].key) continue;
      const int64_t end = s.t0 + int64_t(double(s.nseg) * s.seg_s);
      lo = any ? std::min(lo, s.t0) : s.t0;
      hi = any ? std::max(hi, end) : end;
      any = true;
    }
    return {{lo, 0.0}, {hi, 0.0}};
  }
  static bool is_flyby(std::string_view name, std::string_view key) { return name.size() > key.size() + 1 && name.starts_with(key) && name[key.size()] == ':'; }
  void blend(int i, std::string_view key, const time::Epoch& t, kepler::State& out) const {
    const eph::Series& s = file_.series(size_t(i));
    const int body = std::atoi(s.name.c_str() + key.size() + 1);
    // the middle of the whole window: the widest series of the same name
    double mid = 0, widest = -1;
    for (size_t k = 0; k < file_.size(); ++k) {
      const eph::Series& w = file_.series(k);
      const double len = double(w.nseg) * w.seg_s;
      if (w.name == s.name && len > widest && std::abs(double(t.sec - w.t0) - 0.5 * len) <= 0.5 * len) { widest = len; mid = double(w.t0) + 0.5 * len; }
    }
    const double u = std::clamp((kFar - std::abs(double(t.sec) + t.frac - mid)) / (kFar - kNear), 0.0, 1.0);
    const double w = u * u * (3 - 2 * u);
    kepler::State rel, planet;
    if (w <= 0 || size_t(body) >= planets_->size() || !file_.state_rel(i, t, rel) || !planets_->state(body, t, planet)) return;
    out.r = (1 - w) * out.r + w * (planet.r + rel.r);
    out.v = (1 - w) * out.v + w * (planet.v + rel.v);
  }
  eph::Ephemeris file_;
  const eph::Ephemeris* planets_ = nullptr;
  bool loaded_ = false;
};

// The loaded probe data the app draws from (not owned); null: no probes
inline const Probes*& active_slot() { static const Probes* p = nullptr; return p; }
inline const Probes* active() { return active_slot(); }
inline void set_active(const Probes* p) { active_slot() = p; }

}  // namespace ohop::probes
