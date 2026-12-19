#pragma once
// Offline-first loader and non-blocking CelesTrak auto-refresher for LEO satellites (ISS, Hubble).
// Bundled default TLEs are always active immediately; if data/ephemeris/leo_tle.txt exists, it overrides them;
// in interactive window mode, a detached thread checks CelesTrak if leo_tle.txt is missing or older than 6 hours.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>

#include "data_dir.hpp"
#include "ohop/satellites.hpp"

namespace ohop {

inline satellites::Satellites& global_satellites() {
  static satellites::Satellites s;
  return s;
}

inline std::atomic<bool>& tle_refresh_ready_slot() {
  static std::atomic<bool> f{false};
  return f;
}

inline std::atomic<bool>& tle_refresh_started_slot() {
  static std::atomic<bool> f{false};
  return f;
}

inline void load_satellites() {
  satellites::Satellites& s = global_satellites();
  const std::string p = data_path("ephemeris/leo_tle.txt");
  if (std::filesystem::exists(p)) {
    if (s.load_file(p)) {
      std::fprintf(stderr, "satellites: loaded cached TLEs from %s\n", p.c_str());
    }
  }
  satellites::set_active(&s);
}

inline void start_tle_refresh_async() {
  if (tle_refresh_started_slot().exchange(true, std::memory_order_acq_rel)) return;
  const std::filesystem::path target = std::filesystem::absolute(data_path("ephemeris/leo_tle.txt"));
  std::error_code ec;
  if (std::filesystem::exists(target, ec)) {
    const auto mtime = std::filesystem::last_write_time(target, ec);
    if (!ec) {
      const auto age = std::filesystem::file_time_type::clock::now() - mtime;
      if (age < std::chrono::hours(6)) return;
    }
  }
  std::thread([target]() {
    std::error_code ec2;
    std::filesystem::create_directories(target.parent_path(), ec2);
    const std::filesystem::path tmp_file = target.string() + ".tmp";
    const std::string q_tmp = "'" + tmp_file.string() + "'";
    const std::string cmd =
        "curl -fsS --max-time 8 \"https://celestrak.org/NORAD/elements/gp.php?CATNR=25544&FORMAT=TLE\" > " + q_tmp +
        " && printf '\\n' >> " + q_tmp +
        " && curl -fsS --max-time 8 \"https://celestrak.org/NORAD/elements/gp.php?CATNR=20580&FORMAT=TLE\" >> " + q_tmp;
    if (std::system(cmd.c_str()) == 0) {
      satellites::Satellites check;
      if (check.load_file(tmp_file.string())) {
        std::filesystem::rename(tmp_file, target, ec2);
        if (!ec2) {
          tle_refresh_ready_slot().store(true, std::memory_order_release);
          return;
        }
      }
    }
    std::filesystem::remove(tmp_file, ec2);
  }).detach();
}

inline bool poll_tle_refresh() {
  if (!tle_refresh_ready_slot().exchange(false, std::memory_order_acquire)) return false;
  const std::string p = data_path("ephemeris/leo_tle.txt");
  if (global_satellites().load_file(p)) {
    std::fprintf(stderr, "satellites: updated TLEs from CelesTrak\n");
    return true;
  }
  return false;
}

}  // namespace ohop
