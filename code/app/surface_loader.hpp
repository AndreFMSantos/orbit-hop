#pragma once
// Surface textures from data/textures (tools/fetch_textures.sh). One equirectangular image per body; bodies without one are drawn with a flat albedo.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>

#include "data_dir.hpp"
#include "ohop/surface.hpp"

namespace ohop {

constexpr int kMaxTextureWidth = 8192;  // native 8K (4096/8192 x RGBA8_SRGB, 16K for Earth when GPU supports it)

inline const char* texture_file(std::string_view body) { return surface::texture_file(body); }

// false when the body has no texture or the file is missing (the caller then keeps the flat albedo)
inline bool try_load_surface(std::string_view body, surface::Loaded& out, int max_width = kMaxTextureWidth) {
  const char* f = texture_file(body);
  if (!f) return false;
  std::string err;
  const auto t0 = std::chrono::steady_clock::now();
  if (!surface::load(data_path(std::string("textures/") + f), max_width, out, &err)) {
    std::fprintf(stderr, "no texture for %.*s (%s); flat albedo. Fetch with tools/fetch_textures.sh\n", int(body.size()), body.data(), err.c_str());
    return false;
  }
  std::fprintf(stderr, "texture %s %dx%d in %.2f s\n", f, out.map.w, out.map.h, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
  return true;
}

inline bool try_load_surface_srgb(std::string_view body, surface::LoadedSrgb& out, int max_width = kMaxTextureWidth) {
  const char* f = texture_file(body);
  if (!f) return false;
  std::error_code ec;
  if (body == "earth" && max_width >= 16384 && std::filesystem::exists(data_path("textures/16k_earth_daymap.jpg"), ec)) {
    f = "16k_earth_daymap.jpg";
  }
  std::string err;
  const auto t0 = std::chrono::steady_clock::now();
  if (!surface::load_srgb(data_path(std::string("textures/") + f), max_width, out, &err)) {
    std::fprintf(stderr, "no texture for %.*s (%s); flat albedo. Fetch with tools/fetch_textures.sh\n", int(body.size()), body.data(), err.c_str());
    return false;
  }
  std::fprintf(stderr, "texture %s %dx%d in %.2f s\n", f, out.map.w, out.map.h, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
  return true;
}

// Uploads the textures of `body` to a renderer-like target (Offscreen or the window's Renderer): the surface map, and for the Earth the clouds and city lights.
// Updates the session's texture parameters. `target` needs set_surface_srgb(const SrgbMap*), set_surface_tiles(const LoadedSrgbTiles*), set_extra_srgb(int, const SrgbMap*), max_texture_dim() and surface_texel_angle().
template <class Target, class Sess>
void apply_textures(const std::string_view body, Target& target, Sess& s) {
  const int gpu_max = int(target.max_texture_dim());
  s.surf_tiled = false;
  s.night_tiled = false;
  static double cached_24k_luma = 0;

  bool uploaded = false;
  if (body == "earth" && s.earth_quality == Sess::EarthQuality::Q24K) {
    if (target.has_surface_tiles() && cached_24k_luma > 0) {
      s.surf_texel_angle = target.tiles_texel_angle();
      s.surf_luma = cached_24k_luma;
      s.surf_tiled = true;
      uploaded = true;
    } else {
      std::error_code ec;
      const std::string p24 = data_path("textures/24k_earth_daymap.jpg");
      if (std::filesystem::exists(p24, ec)) {
        surface::LoadedSrgbTiles tiles;
        std::string err;
        const auto t0 = std::chrono::steady_clock::now();
        if (surface::load_srgb_tiles(p24, 4, 2, tiles, &err)) {
          target.set_surface_srgb(nullptr);
          target.set_surface_tiles(&tiles);
          s.surf_texel_angle = target.surface_texel_angle();
          s.surf_luma = cached_24k_luma = tiles.mean_luma;
          s.surf_tiled = true;
          uploaded = true;
          std::fprintf(stderr, "texture 24k_earth_daymap.jpg %dx%d (%dx%d tiles) in %.2f s\n",
                       tiles.full_w, tiles.full_h, tiles.cols, tiles.rows,
                       std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
        }
      }
    }
  } else if (body == "earth") {
    target.set_surface_tiles(nullptr);
  }
  if (!uploaded) {
    int want_w = std::min(kMaxTextureWidth, gpu_max);
    if (body == "earth") {
      want_w = (s.earth_quality == Sess::EarthQuality::Q8K) ? std::min(8192, gpu_max) : std::min(16384, gpu_max);
    }
    surface::LoadedSrgb tex;
    if (try_load_surface_srgb(body, tex, want_w)) {
      target.set_surface_srgb(&tex.map);
      s.surf_texel_angle = target.surface_texel_angle();
      s.surf_luma = tex.mean_luma;
    } else {
      target.set_surface_srgb(nullptr);
      s.surf_texel_angle = 0;
    }
  }
  s.cloud_strength = s.night_gain = 0;
  if (body == "earth" && s.surf_texel_angle > 0) {
    surface::LoadedSrgb cl, nt;
    std::string err;
    const int aux_w = std::min(kMaxTextureWidth, gpu_max);
    if (surface::load_srgb(data_path("textures/8k_earth_clouds.jpg"), aux_w, cl, &err)) { target.set_extra_srgb(0, &cl.map); s.cloud_strength = s.earth_cloud_strength = 1.0; }
    else { target.set_extra_srgb(0, nullptr); s.earth_cloud_strength = 0; }
    bool night_done = false;
    if (s.earth_quality == Sess::EarthQuality::Q24K) {
      if (target.has_night_tiles()) {
        s.night_tiled = true;
        s.night_gain = s.earth_night_gain = kNightLightsRadiance;
        night_done = true;
      } else {
        std::error_code ec;
        std::vector<std::string> nt_paths;
        bool all_exist = true;
        for (int k = 0; k < 8; ++k) {
          const std::string p = data_path("textures/43k_night_" + std::to_string(k) + ".jpg");
          if (!std::filesystem::exists(p, ec)) { all_exist = false; break; }
          nt_paths.push_back(p);
        }
        if (all_exist) {
          surface::LoadedSrgbTiles nt_tiles;
          const auto t0 = std::chrono::steady_clock::now();
          if (surface::load_srgb_tile_files(nt_paths, 4, 2, nt_tiles, &err)) {
            target.set_extra_srgb(1, nullptr);
            target.set_night_tiles(&nt_tiles);
            s.night_tiled = true;
            s.night_gain = s.earth_night_gain = kNightLightsRadiance;
            night_done = true;
            std::fprintf(stderr, "texture 43k_night (4x2 tiles, %dx%d) in %.2f s\n",
                         nt_tiles.full_w, nt_tiles.full_h,
                         std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
          }
        }
      }
    } else {
      target.set_night_tiles(nullptr);
    }
    if (!night_done) {
      if (surface::load_srgb(data_path("textures/8k_earth_nightmap.jpg"), aux_w, nt, &err)) { target.set_extra_srgb(1, &nt.map); s.night_gain = s.earth_night_gain = kNightLightsRadiance; }
      else { target.set_extra_srgb(1, nullptr); s.earth_night_gain = 0; }
    }
  } else {
    if (s.earth_cloud_strength == 0) target.set_extra_srgb(0, nullptr);
    if (s.earth_night_gain == 0) target.set_extra_srgb(1, nullptr);
  }
}

// The maps of the bodies that are not in focus (Session::ctx_tex): loads and uploads the wanted ones, at most `budget` per call (0 = all), largest on the
// screen first; a decode costs 0.1-0.5 s, so the window takes one per frame and the bodies pop in. 2048 x 1024 per layer (box-filtered from the 4k/8k
// sources). `target` needs set_body_texture(int, const Skymap&). Returns how many were uploaded.
template <class Target, class Sess>
int apply_context_textures(Target& target, Sess& s, int height, int budget = 1, double min_px = 2.0) {
  int done = 0;
  for (const int i : s.wanted_context_textures(height, min_px)) {
    if (budget > 0 && done >= budget) break;
    surface::LoadedSrgb tex;
    auto& slot = s.ctx_tex[size_t(i)];
    const std::string_view bname = bodies::catalogue()[size_t(i)].name;
    if (try_load_surface_srgb(bname, tex, 2048) && target.set_body_texture_srgb(i, tex.map)) {
      slot.texel_angle = 2.0 * M_PI / double(tex.map.w);
      slot.luma = tex.mean_luma;
      if (bname == "earth") {
        std::string err;
        surface::LoadedSrgb cl, nt;
        if (s.earth_cloud_strength == 0 && surface::load_srgb(data_path("textures/8k_earth_clouds.jpg"), 2048, cl, &err)) {
          target.set_extra_srgb(0, &cl.map); s.earth_cloud_strength = 1.0;
        }
        if (s.earth_night_gain == 0 && surface::load_srgb(data_path("textures/8k_earth_nightmap.jpg"), 2048, nt, &err)) {
          target.set_extra_srgb(1, &nt.map); s.earth_night_gain = kNightLightsRadiance;
        }
      }
    } else {
      slot.failed = true;
    }
    ++done;
  }
  return done;
}

}  // namespace ohop
