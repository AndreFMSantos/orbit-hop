#pragma once
// The frame: pass 1 ray-casts the scene into an RGBA16F target, pass 2 tone-maps it into an 8-bit UNORM target (swapchain or offscreen).
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

#include "ohop/atmosphere.hpp"
#include "ohop/bodies.hpp"
#include "resources.hpp"
#include "sky.hpp"

namespace ohop::gfx {

constexpr int kMaxBodies = 40, kMaxOccluders = 6, kMaxRings = 4;  // 40 x 336 bytes keeps the scene block under the 16 KiB every Vulkan device offers
constexpr int kBodyTexLayers = int(ohop::bodies::kCount) + 1, kBodyTexWidth = 2048, kBodyTexHeight = 1024;  // maps of the bodies not in focus: one layer per catalogue index, 2048 x 1024

// std140, mirrors `Scene` in shaders/scene.frag
struct BodyParams {
  float dir[4];   // unit vector to the (retarded) centre in the rest frame, distance
  float phys[4];  // radius, albedo, emitted radiance (0 = reflective), blackbody temperature of the light (K)
  float sun[4];   // unit vector body -> Sun, irradiance relative to 1 au
  float obs[4];   // direction of the centre in the observer frame, Doppler factor there
  float occ[kMaxOccluders][4];  // spheres that can shadow this body: centre relative to its centre (m), radius (m); radius 0 = unused
  float atm0[4];  // atmosphere: Rayleigh scale height (m), Mie scale height (m), top above the surface (m, 0 = no atmosphere), Mie asymmetry g
  float atm1[4];  // Rayleigh scattering coefficient per metre (rgb) at the surface
  float atm2[4];  // Mie scattering coefficient per metre (rgb)
  float atm3[4];  // haze absorption coefficient per metre (rgb), same scale height as the Mie layer: it dims the light, it does not scatter it
  float rot[3][4];  // rows of the ICRF -> body-fixed rotation, for the body's own layer of the surface-map array (see tex)
  float tex[4];     // texel angle (rad) of the body's layer in the surface-map array (0 = none: flat albedo), mean luminance of the map, layer index
  float geo[4];     // x observed angular radius asin(R / dist) / D (rad), y 1 = x is set (0: the shader computes it, for builders that fill the array by hand)
  float atm4[4];    // ozone absorption per metre at the peak of its layer (rgb); w = 1 + layer of the atmosphere LUTs (atmosphere::lut_layer; 0 = no atmosphere drawn)
  float shape[4];   // v3: semi-axes along the body-fixed x y z in units of phys.x (the mean radius); w = 1: a triaxial ellipsoid oriented by rot (0: a sphere)
};
// v3 block 6: the spacecraft models (core/include/ohop/craft.hpp), in their own uniform block (binding 11) so each block stays under 16 KiB
constexpr int kMaxCraft = 2, kMaxParts = 64;
struct CraftParams {
  float pos[4];    // xyz the craft's origin relative to the camera (m, rest frame), w its bounding radius (m); w = 0: unused
  float sun[4];    // xyz unit vector to the Sun, w irradiance relative to 1 au times the visible fraction of the Sun's disc (eclipses)
  float shine[4];  // xyz unit vector to the planet that lights it, w that planet's mean radiance over its disc (shader units)
  float misc[4];   // x sin of the planet's angular radius (0 = no planet light), y first part, z number of parts, w colour temperature of sunlight (K)
  float flags[4];  // x 1 = draw each part in a flat value (its index + 1), for the selftest; y 1 = shadows between parts
};
struct PartParams {
  float c[4];      // xyz centre relative to the camera (m, rest frame), w kind (0 prism, 1 cylinder, 2 dish)
  float ex[4];     // xyz local x axis (rest frame, unit), w half extent along it (m)
  float ey[4];
  float ez[4];
  float mat[4];    // rgb diffuse albedo, w sides of a prism
  float spec[4];   // rgb specular reflectance at normal incidence, w Blinn-Phong exponent
};
struct CraftBlock {
  CraftParams craft[kMaxCraft];
  PartParams parts[kMaxParts];
};
struct RingParams {
  float pole[4];  // unit normal of the ring plane (ICRF), index of the body the rings belong to (-1 = unused)
  float misc[4];  // ring system id, scattering albedo, inner radius (km), outer radius (km)
};
struct SceneParams {
  float fwd[4];
  float right[4];
  float up[4];
  float view[4];     // tan(fov_y / 2), width, height
  float skyp[4];     // sky gain, sky texel angle in rad (0 = no sky), flags (1 aberration, 2 Doppler)
  float motion[4];   // unit velocity vector, rapidity
  float motion2[4];  // gamma, 1 - beta, beta, number of bodies
  float rot0[4];     // rows of the ICRF -> body-fixed rotation of the textured body
  float rot1[4];
  float rot2[4];
  float surf[4];     // surface texel angle in rad (0 = none), index of the textured body, mean luminance of the texture
  float extra[4];    // x: eclipses on (1) / off (0); y: night-lights radiance (0 = none); z: cloud cover strength (0 = none); w: Sun limb darkening on (1)
  float gain[4];     // x: object gain (see shaders/scene.frag), 1 = physical; a zeroed SceneParams draws black bodies, so every builder sets it
  float cull[4];     // x: 1 = draw only the bodies listed in vis (motion2[3] of them); 0 = bodies 0..motion2[3]-1 (builders that fill the array directly)
  int32_t vis[kMaxBodies / 4][4];  // indices into bodies[] of the bodies that can touch the screen (Session::scene)
  RingParams rings[kMaxRings];
  BodyParams bodies[kMaxBodies];
  CraftBlock craft;  // uploaded to its own buffer (binding 11); everything above goes to binding 0
};
constexpr size_t kSceneBlockBytes = sizeof(SceneParams) - sizeof(CraftBlock);
static_assert(offsetof(SceneParams, craft) == kSceneBlockBytes, "the craft block must be the tail of SceneParams");
static_assert(kSceneBlockBytes <= 16384 && sizeof(CraftBlock) <= 16384, "each uniform block must fit the 16 KiB every Vulkan device offers");

// Post-processing (the tone-map pass). Physical default: exposure only. The session keeps it at 1 and meters objects with SceneParams::gain instead. bloom is an AESTHETIC glare (0 = off).
// mode 1 = HDR10 video (BT.2020, PQ, exact up to 10000 nits); mode 2 = HDR window (the same with a shoulder to `peak` and the UI image composited).
struct PostParams {
  float exposure = 1.0f;
  float bloom = 0.0f;         // 0..1: share of the image replaced by a wide blur of itself (mip chain, ~8-256 px)
  float mode = 0.0f;          // 0 = sRGB, 1 = HDR10 video into a 16-bit target, 2 = HDR window into an A2B10G10R10 swapchain
  float paper_white = 203.0f; // nits that a value of 1.0 (after exposure) becomes in HDR10 (ITU-R BT.2408 reference white)
  float peak = 1000.0f;       // mode 2: the display's peak luminance, nits (the shoulder tends to it)
  float ui_white = 203.0f;    // mode 2: nits of the UI's white
  float pad[2] = {0, 0};
};

struct Timings {
  double scene_ms = 0, tonemap_ms = 0;
};

class Renderer {
 public:
  static constexpr int kSlots = 2;  // frames in flight
  static constexpr VkFormat kHdrFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
  static constexpr VkFormat kLdrFormat = VK_FORMAT_B8G8R8A8_UNORM;
  static constexpr VkFormat kHdr10Format = VK_FORMAT_R16G16B16A16_UNORM;
  static constexpr VkFormat kHdr10WindowFormat = VK_FORMAT_A2B10G10R10_UNORM_PACK32;  // with VK_COLOR_SPACE_HDR10_ST2084_EXT

  Renderer(Context& c, std::string shader_dir);
  ~Renderer();
  Renderer(const Renderer&) = delete;
  Renderer& operator=(const Renderer&) = delete;

  // (re)bind the HDR target the tone-map pass reads; the GPU must be idle
  void bind_hdr(VkImageView hdr_view);
  // (re)bind the UI image the HDR window mode composites (RGBA8 UNORM, the size of the target, SHADER_READ_ONLY when recorded); null = none
  void bind_ui(VkImageView ui_view);

  // Records both passes. Layouts: hdr is taken from UNDEFINED and left SHADER_READ_ONLY; ldr is taken from UNDEFINED and left COLOR_ATTACHMENT.
  void record(VkCommandBuffer cmd, int slot, const SceneParams& p, const PostParams& post, const Image& hdr, VkImage ldr_image, VkImageView ldr_view, VkFormat ldr_format = kLdrFormat);
  void record(VkCommandBuffer cmd, int slot, const SceneParams& p, float exposure, const Image& hdr, VkImage ldr_image, VkImageView ldr_view) {
    PostParams post;
    post.exposure = exposure;
    record(cmd, slot, p, post, hdr, ldr_image, ldr_view);
  }
  static uint32_t hdr_mips(uint32_t w, uint32_t h) { uint32_t m = 1; while ((std::max(w, h) >> m) > 0 && m < 9) ++m; return m; }

  // extra surface textures of the focus body (0 = clouds, 1 = night lights); nullptr removes them
  void set_extra(int which, const sky::Skymap* map);
  void set_extra_srgb(int which, const surface::SrgbMap* map);

  // Re-reads the .spv files and rebuilds both pipelines (GPU idle). On any failure the old pipelines stay and false is returned.
  bool reload_shaders();

  // sky map (replaces the previous one; the GPU must be idle). Until called, a 1x1 black texture is bound.
  void set_sky(const sky::Skymap& map);
  double sky_texel_angle() const { return sky_.texel_angle; }

  // surface (albedo) texture of the body (replaces the previous one; GPU idle); nullptr removes it. Equirectangular, east to the right.
  void set_surface(const sky::Skymap* map);
  void set_surface_srgb(const surface::SrgbMap* map);
  void set_surface_tiles(const surface::LoadedSrgbTiles* tiles);
  void set_night_tiles(const surface::LoadedSrgbTiles* tiles);
  bool has_surface_tiles() const { return surf_tiles_.view != VK_NULL_HANDLE; }
  bool has_night_tiles() const { return night_tiles_.view != VK_NULL_HANDLE; }
  double tiles_texel_angle() const { return surf_tiles_texel_angle_; }
  double surface_texel_angle() const { return surf_tiles_texel_angle_ > 0 ? surf_tiles_texel_angle_ : surf_.texel_angle; }
  uint32_t max_texture_dim() const { return c_.props.limits.maxImageDimension2D; }
  // Map of a body that is not the one in focus (layer = its catalogue index; GPU idle). It must be kBodyTexWidth x kBodyTexHeight; false otherwise.
  bool set_body_texture(int layer, const sky::Skymap& map);
  bool set_body_texture_srgb(int layer, const surface::SrgbMap& map);
  // the atmosphere LUTs of one layer (atmosphere::kLutBodies order), rebuilt for these parameters (GPU idle). The constructor builds all of them.
  void set_atmosphere(int layer, const atmosphere::Params& p, double radius);

  Timings timings(int slot) const;  // after the slot's work has finished

 private:
  VkShaderModule load_module(const std::string& name) const;
  VkPipeline make_pipeline(VkShaderModule vert, VkShaderModule frag, VkPipelineLayout layout, VkFormat color_format);

  Context& c_;
  std::string dir_;
  VkDescriptorSetLayout scene_dsl_ = VK_NULL_HANDLE, tone_dsl_ = VK_NULL_HANDLE;
  VkPipelineLayout scene_pl_ = VK_NULL_HANDLE, tone_pl_ = VK_NULL_HANDLE;
  VkPipeline scene_pipe_ = VK_NULL_HANDLE, tone_pipe_ = VK_NULL_HANDLE, tone_pipe16_ = VK_NULL_HANDLE, tone_pipe10_ = VK_NULL_HANDLE;
  VkShaderModule vert_ = VK_NULL_HANDLE, scene_frag_ = VK_NULL_HANDLE, tone_frag_ = VK_NULL_HANDLE;
  VkDescriptorPool pool_ = VK_NULL_HANDLE;
  VkSampler sampler_ = VK_NULL_HANDLE;
  std::array<VkDescriptorSet, kSlots> scene_set_{}, tone_set_{};
  std::array<Buffer, kSlots> ubo_{}, craft_ubo_{};
  VkQueryPool queries_ = VK_NULL_HANDLE;
  VkSampler sky_sampler_ = VK_NULL_HANDLE, tile_sampler_ = VK_NULL_HANDLE;
  SkyTexture sky_, surf_, clouds_, night_;
  SkyArray bodies_, surf_tiles_, surf_tiles_stub_, night_tiles_, atm_trans_, atm_ms_;
  void upload_atmosphere(int layer, const atmosphere::Luts& l);
  double surf_tiles_texel_angle_ = 0;
  Image dop_, ui_stub_;
  VkSampler dop_sampler_ = VK_NULL_HANDLE;
  void bind_view(uint32_t binding, VkImageView v, VkSampler s);
};

}  // namespace ohop::gfx
