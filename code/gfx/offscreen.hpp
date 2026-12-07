#pragma once
// Headless rendering: no window, no surface. Used by --shot, the selftest and the golden tests, so it runs over SSH.
#include <cstdint>
#include <vector>

#include "renderer.hpp"

namespace ohop::gfx {

struct Shot {
  int w = 0, h = 0;
  std::vector<float> hdr;       // RGBA, linear, w*h*4
  std::vector<uint8_t> ldr;     // RGBA8 as displayed (BGRA swizzled to RGBA), w*h*4 (empty in HDR10 mode)
  std::vector<uint16_t> ldr16;  // RGBA16 UNORM, PQ-encoded BT.2020, in HDR10 mode
  Timings timings;
};

class Offscreen {
 public:
  Offscreen(Context& c, std::string shader_dir) : c_(c), r_(c, std::move(shader_dir)) {}
  ~Offscreen();
  void load_sky(const sky::Skymap& m) { r_.set_sky(m); }
  double sky_texel_angle() const { return r_.sky_texel_angle(); }
  void set_surface(const sky::Skymap* m) { r_.set_surface(m); }
  double surface_texel_angle() const { return r_.surface_texel_angle(); }
  bool set_body_texture(int layer, const sky::Skymap& m) { return r_.set_body_texture(layer, m); }
  Shot render(const SceneParams& p, float exposure, int w, int h) {
    PostParams post;
    post.exposure = exposure;
    post.bloom = bloom_;
    post.mode = hdr10_ ? 1.0f : 0.0f;
    return render(p, post, w, h);
  }
  Shot render(const SceneParams& p, const PostParams& post, int w, int h);
  void set_bloom(float b) { bloom_ = b; }
  void set_hdr10(bool on) { hdr10_ = on; }
  void set_extra(int which, const sky::Skymap* m) { r_.set_extra(which, m); }

 private:
  Context& c_;
  Renderer r_;
  Image hdr_, ldr_;
  float bloom_ = 0.0f;
  bool hdr10_ = false;
  bool ldr_is16_ = false;
  Buffer hdr_buf_, ldr_buf_;
};

}  // namespace ohop::gfx
