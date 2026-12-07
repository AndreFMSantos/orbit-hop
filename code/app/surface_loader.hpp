#pragma once
// Surface textures from data/textures (tools/fetch_textures.sh). One equirectangular image per body; bodies without one are drawn with a flat albedo.
#include <chrono>
#include <cstdio>
#include <string>
#include <string_view>

#include "data_dir.hpp"
#include "ohop/surface.hpp"

namespace ohop {

constexpr int kMaxTextureWidth = 4096;  // 8k sources are box-filtered down: 4096 x 2048 x RGBA16F = 64 MB (+ mips) per body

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

// Uploads the textures of `body` to a renderer-like target (Offscreen or the window's Renderer): the surface map, and for the Earth the clouds and city lights.
// Updates the session's texture parameters. `target` needs set_surface(const Skymap*), set_extra(int, const Skymap*) and surface_texel_angle().
template <class Target, class Sess>
void apply_textures(const std::string_view body, Target& target, Sess& s) {
  surface::Loaded tex;
  if (try_load_surface(body, tex)) {
    target.set_surface(&tex.map);
    s.surf_texel_angle = target.surface_texel_angle();
    s.surf_luma = tex.mean_luma;
  } else {
    target.set_surface(nullptr);
    s.surf_texel_angle = 0;
  }
  s.cloud_strength = s.night_gain = 0;
  if (body == "earth" && s.surf_texel_angle > 0) {
    surface::Loaded cl, nt;
    std::string err;
    if (surface::load(data_path("textures/8k_earth_clouds.jpg"), kMaxTextureWidth, cl, &err)) { target.set_extra(0, &cl.map); s.cloud_strength = s.earth_cloud_strength = 1.0; }
    else { target.set_extra(0, nullptr); s.earth_cloud_strength = 0; }
    if (surface::load(data_path("textures/8k_earth_nightmap.jpg"), kMaxTextureWidth, nt, &err)) { target.set_extra(1, &nt.map); s.night_gain = s.earth_night_gain = kNightLightsRadiance; }
    else { target.set_extra(1, nullptr); s.earth_night_gain = 0; }
  } else {
    if (s.earth_cloud_strength == 0) target.set_extra(0, nullptr);
    if (s.earth_night_gain == 0) target.set_extra(1, nullptr);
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
    surface::Loaded tex;
    auto& slot = s.ctx_tex[size_t(i)];
    const std::string_view bname = bodies::catalogue()[size_t(i)].name;
    if (try_load_surface(bname, tex, 2048) && target.set_body_texture(i, tex.map)) {
      slot.texel_angle = 2.0 * M_PI / double(tex.map.w);
      slot.luma = tex.mean_luma;
      if (bname == "earth") {
        std::string err;
        surface::Loaded cl, nt;
        if (s.earth_cloud_strength == 0 && surface::load(data_path("textures/8k_earth_clouds.jpg"), 2048, cl, &err)) {
          target.set_extra(0, &cl.map); s.earth_cloud_strength = 1.0;
        }
        if (s.earth_night_gain == 0 && surface::load(data_path("textures/8k_earth_nightmap.jpg"), 2048, nt, &err)) {
          target.set_extra(1, &nt.map); s.earth_night_gain = kNightLightsRadiance;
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
