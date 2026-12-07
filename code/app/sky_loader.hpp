#pragma once
#include <chrono>
#include <cstdio>
#include <string>

#include "data_dir.hpp"
#include "ohop/exr_loader.hpp"

namespace ohop {

// Reads the default sky map. Returns false (with a message) when the file is not there: the app then runs on a black sky.
inline bool try_load_sky(sky::Skymap& map) {
  const std::string path = data_path("sky/starmap_2020_8k.exr");
  std::string err;
  const auto t0 = std::chrono::steady_clock::now();
  if (!sky::load_exr_half(path, map, &err)) {
    std::fprintf(stderr, "no sky map (%s); continuing with a black sky. Fetch it with black-hole-sim tools/fetch_sky.sh or set OHOP_DATA.\n", err.c_str());
    return false;
  }
  std::fprintf(stderr, "sky map %dx%d read in %.2f s\n", map.w, map.h, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
  return true;
}

}  // namespace ohop
