#include "resources.hpp"

namespace ohop::gfx {

Image create_image(Context& c, VkExtent2D extent, VkFormat format, VkImageUsageFlags usage, uint32_t mips) {
  Image img;
  img.mips = mips;
  img.format = format;
  img.extent = extent;
  VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  ci.imageType = VK_IMAGE_TYPE_2D;
  ci.format = format;
  ci.extent = {extent.width, extent.height, 1};
  ci.mipLevels = mips;
  ci.arrayLayers = 1;
  ci.samples = VK_SAMPLE_COUNT_1_BIT;
  ci.tiling = VK_IMAGE_TILING_OPTIMAL;
  ci.usage = usage;
  ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  VmaAllocationCreateInfo ai{};
  ai.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
  VK_CHECK(vmaCreateImage(c.vma, &ci, &ai, &img.image, &img.alloc, nullptr));
  VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  vi.image = img.image;
  vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
  vi.format = format;
  vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mips, 0, 1};
  VK_CHECK(vkCreateImageView(c.device, &vi, nullptr, &img.view));
  if (mips > 1) {
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VK_CHECK(vkCreateImageView(c.device, &vi, nullptr, &img.view0));
  } else {
    img.view0 = img.view;
  }
  return img;
}

void destroy_image(Context& c, Image& img) {
  if (img.view0 && img.view0 != img.view) vkDestroyImageView(c.device, img.view0, nullptr);
  if (img.view) vkDestroyImageView(c.device, img.view, nullptr);
  if (img.image) vmaDestroyImage(c.vma, img.image, img.alloc);
  img = {};
}

Buffer create_buffer(Context& c, VkDeviceSize size, VkBufferUsageFlags usage, BufferKind kind) {
  Buffer b;
  b.size = size;
  VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  ci.size = size;
  ci.usage = usage;
  VmaAllocationCreateInfo ai{};
  ai.usage = VMA_MEMORY_USAGE_AUTO;
  ai.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT |
             (kind == BufferKind::Upload ? VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT : VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT);
  VmaAllocationInfo info{};
  VK_CHECK(vmaCreateBuffer(c.vma, &ci, &ai, &b.buffer, &b.alloc, &info));
  b.mapped = info.pMappedData;
  return b;
}

void destroy_buffer(Context& c, Buffer& b) {
  if (b.buffer) vmaDestroyBuffer(c.vma, b.buffer, b.alloc);
  b = {};
}

void transition(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to, uint32_t base_mip, uint32_t levels, uint32_t base_layer, uint32_t layers) {
  VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
  b.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
  b.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
  b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
  b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
  b.oldLayout = from;
  b.newLayout = to;
  b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  b.image = image;
  b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, base_mip, levels, base_layer, layers};
  VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
  d.imageMemoryBarrierCount = 1;
  d.pImageMemoryBarriers = &b;
  vkCmdPipelineBarrier2(cmd, &d);
}

}  // namespace ohop::gfx
