#pragma once
// The sky map as a sampled RGBA16F texture with a full mip chain (generated on the GPU by blits).
#include "ohop/skymap.hpp"
#include "ohop/surface.hpp"
#include "resources.hpp"

namespace ohop::gfx {

struct SkyTexture {
  Image image;
  double texel_angle = 0;  // radians per texel along the equator (2 pi / width); 0 = no sky
};

SkyTexture create_sky_texture(Context& c, const sky::Skymap& map);
SkyTexture create_srgb_texture(Context& c, const surface::SrgbMap& map);
void destroy_sky_texture(Context& c, SkyTexture& t);

// A fixed-size 2D array of equirectangular maps with full mip chains, one layer per body (the surface maps of the bodies that are not in focus). All
// layers exist from the start (black, so a layer nobody filled samples as black); fill_layer() uploads one map of exactly the array's size.
struct SkyArray {
  VkImage image = VK_NULL_HANDLE;
  VmaAllocation alloc = nullptr;
  VkImageView view = VK_NULL_HANDLE;
  uint32_t w = 0, h = 0, layers = 0, mips = 1;
};
SkyArray create_sky_array(Context& c, uint32_t w, uint32_t h, uint32_t layers);
SkyArray create_srgb_array(Context& c, uint32_t w, uint32_t h, uint32_t layers);
bool fill_sky_layer(Context& c, SkyArray& a, uint32_t layer, const sky::Skymap& map);  // false when the map's size is not the array's
bool fill_srgb_layer(Context& c, SkyArray& a, uint32_t layer, const surface::SrgbMap& map);
void destroy_sky_array(Context& c, SkyArray& a);

}  // namespace ohop::gfx
