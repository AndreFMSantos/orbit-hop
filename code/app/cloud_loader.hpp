#pragma once
// Near-real-time global Earth cloud layer loader and automatic non-blocking refresher.
// Downloads a 4096x2048 global satellite cloud composite into data/textures/live_earth_clouds.jpg when older than 3 hours,
// and switches Earth's cloud slot automatically when the simulated epoch is within +/-3 days of today (falling back to the static map otherwise).
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <string>
#include <sys/stat.h>
#include <thread>

#include "data_dir.hpp"
#include "ohop/bodies.hpp"
#include "ohop/surface.hpp"
#include "ohop/timebase.hpp"
#include "surface_loader.hpp"

namespace ohop {

inline std::string live_clouds_path() { return data_path("textures/live_earth_clouds.jpg"); }

inline std::atomic<bool>& cloud_refresh_ready_slot() {
  static std::atomic<bool> f{false};
  return f;
}

inline std::atomic<bool>& cloud_refresh_started_slot() {
  static std::atomic<bool> f{false};
  return f;
}

inline bool has_live_clouds_file() {
  std::error_code ec;
  return std::filesystem::exists(live_clouds_path(), ec);
}

inline std::string live_clouds_timestamp() {
  const std::string p = live_clouds_path();
  struct stat st{};
  if (::stat(p.c_str(), &st) != 0) return "";
  std::tm tm{};
  const std::time_t mtime = st.st_mtime;
  gmtime_r(&mtime, &tm);
  char buf[32];
  std::snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d UTC",
                tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min);
  return buf;
}

inline void start_cloud_refresh_async() {
  if (cloud_refresh_started_slot().exchange(true, std::memory_order_acq_rel)) return;
  const std::filesystem::path target = std::filesystem::absolute(live_clouds_path());
  std::error_code ec;
  if (std::filesystem::exists(target, ec)) {
    const auto mtime = std::filesystem::last_write_time(target, ec);
    if (!ec) {
      const auto age = std::filesystem::file_time_type::clock::now() - mtime;
      if (age < std::chrono::hours(3)) return;
    }
  }
  std::thread([target]() {
    std::error_code ec2;
    std::filesystem::create_directories(target.parent_path(), ec2);
    const std::filesystem::path tmp_file = target.string() + ".tmp";
    const std::string q_tmp = "'" + tmp_file.string() + "'";
    const std::string cmd =
        "curl -fsS --max-time 20 \"https://clouds.matteason.co.uk/images/8192x4096/clouds.jpg\" -o " + q_tmp;
    if (std::system(cmd.c_str()) == 0) {
      surface::Loaded check;
      std::string err;
      if (surface::load(tmp_file.string(), 256, check, &err)) {
        std::filesystem::rename(tmp_file, target, ec2);
        if (!ec2) {
          cloud_refresh_ready_slot().store(true, std::memory_order_release);
          return;
        }
      }
    }
    std::filesystem::remove(tmp_file, ec2);
  }).detach();
}

inline bool poll_cloud_refresh() {
  return cloud_refresh_ready_slot().exchange(false, std::memory_order_acquire);
}

inline bool epoch_is_near_now(const time::Epoch& e) {
  const std::time_t now_t = std::time(nullptr);
  std::tm tm{};
  gmtime_r(&now_t, &tm);
  const time::Epoch now_epoch = time::from_calendar(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                                                    tm.tm_hour, tm.tm_min, double(tm.tm_sec));
  return std::abs(time::diff(e, now_epoch)) <= 3.0 * 86400.0;
}

template <class Target, class Sess>
bool upload_earth_clouds(Target& target, Sess& s, bool use_live, int max_width = kMaxTextureWidth) {
  surface::LoadedSrgb cl;
  std::string err;
  bool loaded_live = false;
  if (use_live && has_live_clouds_file()) {
    if (surface::load_srgb(live_clouds_path(), max_width, cl, &err)) {
      loaded_live = true;
    }
  }
  if (!loaded_live) {
    if (!surface::load_srgb(data_path("textures/8k_earth_clouds.jpg"), max_width, cl, &err)) {
      return false;
    }
  }
  target.set_extra_srgb(0, &cl.map);
  s.earth_cloud_strength = 1.0;
  const auto& cat = bodies::catalogue();
  const int sb = s.surface_body();
  if (sb >= 0 && sb < int(cat.size()) && cat[size_t(sb)].name == "earth" && s.surf_texel_angle > 0) {
    s.cloud_strength = 1.0;
  }
  s.live_clouds_active = loaded_live;
  s.live_clouds_stamp = loaded_live ? live_clouds_timestamp() : "";
  return true;
}

}  // namespace ohop
