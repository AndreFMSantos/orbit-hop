#include "sky.hpp"

#include <algorithm>
#include <bit>
#include <cstring>

namespace ohop::gfx {
namespace {

void upload_and_mip(Context& c, SkyTexture& t, uint32_t w, uint32_t h, uint32_t mips, const Buffer& stage) {
  c.submit_now([&](VkCommandBuffer cmd) {
    transition(cmd, t.image.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, mips);
    const VkBufferImageCopy region{0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {w, h, 1}};
    vkCmdCopyBufferToImage(cmd, stage.buffer, t.image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    int32_t mw = int32_t(w), mh = int32_t(h);
    for (uint32_t i = 1; i < mips; ++i) {
      transition(cmd, t.image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, i - 1, 1);
      const int32_t nw = std::max(mw / 2, 1), nh = std::max(mh / 2, 1);
      VkImageBlit blit{};
      blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i - 1, 0, 1};
      blit.srcOffsets[1] = {mw, mh, 1};
      blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i, 0, 1};
      blit.dstOffsets[1] = {nw, nh, 1};
      vkCmdBlitImage(cmd, t.image.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, t.image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
      mw = nw;
      mh = nh;
    }
    if (mips > 1) transition(cmd, t.image.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, mips - 1);
    transition(cmd, t.image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, mips - 1, 1);
  });
}

}  // namespace

SkyTexture create_sky_texture(Context& c, const sky::Skymap& map) {
  const uint32_t w = uint32_t(map.w), h = uint32_t(map.h);
  const uint32_t mips = 1 + uint32_t(std::bit_width(std::max(w, h))) - 1;  // floor(log2(max)) + 1
  SkyTexture t;
  t.texel_angle = 2.0 * M_PI / double(w);
  t.image = create_image(c, {w, h}, VK_FORMAT_R16G16B16A16_SFLOAT,
                         VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, mips);

  // staging: RGB halves -> RGBA halves (alpha = 1.0)
  Buffer stage = create_buffer(c, VkDeviceSize(w) * h * 8, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, BufferKind::Upload);
  uint16_t* dst = static_cast<uint16_t*>(stage.mapped);
  for (size_t i = 0, n = size_t(w) * h; i < n; ++i) {
    dst[4 * i] = map.rgb[3 * i];
    dst[4 * i + 1] = map.rgb[3 * i + 1];
    dst[4 * i + 2] = map.rgb[3 * i + 2];
    dst[4 * i + 3] = 0x3C00;
  }
  vmaFlushAllocation(c.vma, stage.alloc, 0, VK_WHOLE_SIZE);
  upload_and_mip(c, t, w, h, mips, stage);
  destroy_buffer(c, stage);
  return t;
}

SkyTexture create_srgb_texture(Context& c, const surface::SrgbMap& map) {
  const uint32_t w = uint32_t(map.w), h = uint32_t(map.h);
  const uint32_t mips = 1 + uint32_t(std::bit_width(std::max(w, h))) - 1;
  SkyTexture t;
  t.texel_angle = 2.0 * M_PI / double(w);
  t.image = create_image(c, {w, h}, VK_FORMAT_R8G8B8A8_SRGB,
                         VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, mips);
  Buffer stage = create_buffer(c, VkDeviceSize(w) * h * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, BufferKind::Upload);
  std::memcpy(stage.mapped, map.rgba.data(), size_t(w) * h * 4);
  vmaFlushAllocation(c.vma, stage.alloc, 0, VK_WHOLE_SIZE);
  upload_and_mip(c, t, w, h, mips, stage);
  destroy_buffer(c, stage);
  return t;
}

void destroy_sky_texture(Context& c, SkyTexture& t) {
  destroy_image(c, t.image);
  t = {};
}

SkyArray create_sky_array_fmt(Context& c, uint32_t w, uint32_t h, uint32_t layers, VkFormat fmt) {
  SkyArray a;
  a.w = w; a.h = h; a.layers = layers;
  a.mips = uint32_t(std::bit_width(std::max(w, h)));
  VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  ci.imageType = VK_IMAGE_TYPE_2D;
  ci.format = fmt;
  ci.extent = {w, h, 1};
  ci.mipLevels = a.mips;
  ci.arrayLayers = layers;
  ci.samples = VK_SAMPLE_COUNT_1_BIT;
  ci.tiling = VK_IMAGE_TILING_OPTIMAL;
  ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
  ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  VmaAllocationCreateInfo ai{};
  ai.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
  VK_CHECK(vmaCreateImage(c.vma, &ci, &ai, &a.image, &a.alloc, nullptr));
  VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  vi.image = a.image;
  vi.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
  vi.format = ci.format;
  vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, a.mips, 0, layers};
  VK_CHECK(vkCreateImageView(c.device, &vi, nullptr, &a.view));
  // black everywhere: clear the whole image once, then leave it readable
  c.submit_now([&](VkCommandBuffer cmd) {
    transition(cmd, a.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, a.mips, 0, layers);
    const VkClearColorValue black{};
    const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, a.mips, 0, layers};
    vkCmdClearColorImage(cmd, a.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &all);
    transition(cmd, a.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, a.mips, 0, layers);
  });
  return a;
}

SkyArray create_sky_array(Context& c, uint32_t w, uint32_t h, uint32_t layers) {
  return create_sky_array_fmt(c, w, h, layers, VK_FORMAT_R16G16B16A16_SFLOAT);
}

SkyArray create_srgb_array(Context& c, uint32_t w, uint32_t h, uint32_t layers) {
  return create_sky_array_fmt(c, w, h, layers, VK_FORMAT_R8G8B8A8_SRGB);
}

bool fill_sky_layer(Context& c, SkyArray& a, uint32_t layer, const sky::Skymap& map) {
  if (layer >= a.layers || uint32_t(map.w) != a.w || uint32_t(map.h) != a.h) return false;
  const uint32_t w = a.w, h = a.h;
  Buffer stage = create_buffer(c, VkDeviceSize(w) * h * 8, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, BufferKind::Upload);
  uint16_t* dst = static_cast<uint16_t*>(stage.mapped);
  for (size_t i = 0, n = size_t(w) * h; i < n; ++i) {
    dst[4 * i] = map.rgb[3 * i];
    dst[4 * i + 1] = map.rgb[3 * i + 1];
    dst[4 * i + 2] = map.rgb[3 * i + 2];
    dst[4 * i + 3] = 0x3C00;
  }
  vmaFlushAllocation(c.vma, stage.alloc, 0, VK_WHOLE_SIZE);
  c.submit_now([&](VkCommandBuffer cmd) {
    constexpr auto kRead = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kDst = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, kSrc = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    transition(cmd, a.image, kRead, kDst, 0, a.mips, layer, 1);
    const VkBufferImageCopy region{0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, layer, 1}, {0, 0, 0}, {w, h, 1}};
    vkCmdCopyBufferToImage(cmd, stage.buffer, a.image, kDst, 1, &region);
    int32_t mw = int32_t(w), mh = int32_t(h);
    for (uint32_t i = 1; i < a.mips; ++i) {
      transition(cmd, a.image, kDst, kSrc, i - 1, 1, layer, 1);
      const int32_t nw = std::max(mw / 2, 1), nh = std::max(mh / 2, 1);
      VkImageBlit blit{};
      blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i - 1, layer, 1};
      blit.srcOffsets[1] = {mw, mh, 1};
      blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i, layer, 1};
      blit.dstOffsets[1] = {nw, nh, 1};
      vkCmdBlitImage(cmd, a.image, kSrc, a.image, kDst, 1, &blit, VK_FILTER_LINEAR);
      mw = nw; mh = nh;
    }
    transition(cmd, a.image, kSrc, kRead, 0, a.mips - 1, layer, 1);
    transition(cmd, a.image, kDst, kRead, a.mips - 1, 1, layer, 1);
  });
  destroy_buffer(c, stage);
  return true;
}

bool fill_srgb_layer(Context& c, SkyArray& a, uint32_t layer, const surface::SrgbMap& map) {
  if (layer >= a.layers || uint32_t(map.w) != a.w || uint32_t(map.h) != a.h) return false;
  const uint32_t w = a.w, h = a.h;
  Buffer stage = create_buffer(c, VkDeviceSize(w) * h * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, BufferKind::Upload);
  std::memcpy(stage.mapped, map.rgba.data(), size_t(w) * h * 4);
  vmaFlushAllocation(c.vma, stage.alloc, 0, VK_WHOLE_SIZE);
  c.submit_now([&](VkCommandBuffer cmd) {
    constexpr auto kRead = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kDst = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, kSrc = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    transition(cmd, a.image, kRead, kDst, 0, a.mips, layer, 1);
    const VkBufferImageCopy region{0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, layer, 1}, {0, 0, 0}, {w, h, 1}};
    vkCmdCopyBufferToImage(cmd, stage.buffer, a.image, kDst, 1, &region);
    int32_t mw = int32_t(w), mh = int32_t(h);
    for (uint32_t i = 1; i < a.mips; ++i) {
      transition(cmd, a.image, kDst, kSrc, i - 1, 1, layer, 1);
      const int32_t nw = std::max(mw / 2, 1), nh = std::max(mh / 2, 1);
      VkImageBlit blit{};
      blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i - 1, layer, 1};
      blit.srcOffsets[1] = {mw, mh, 1};
      blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i, layer, 1};
      blit.dstOffsets[1] = {nw, nh, 1};
      vkCmdBlitImage(cmd, a.image, kSrc, a.image, kDst, 1, &blit, VK_FILTER_LINEAR);
      mw = nw; mh = nh;
    }
    transition(cmd, a.image, kSrc, kRead, 0, a.mips - 1, layer, 1);
    transition(cmd, a.image, kDst, kRead, a.mips - 1, 1, layer, 1);
  });
  destroy_buffer(c, stage);
  return true;
}

void destroy_sky_array(Context& c, SkyArray& a) {
  if (a.view) vkDestroyImageView(c.device, a.view, nullptr);
  if (a.image) vmaDestroyImage(c.vma, a.image, a.alloc);
  a = {};
}

}  // namespace ohop::gfx
