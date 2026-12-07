#pragma once
// Images, buffers and layout transitions (thin wrappers over VMA).
#include "context.hpp"

namespace ohop::gfx {

struct Image {
  VkImage image = VK_NULL_HANDLE;
  VmaAllocation alloc = nullptr;
  VkImageView view = VK_NULL_HANDLE;       // all mip levels (for sampling)
  VkImageView view0 = VK_NULL_HANDLE;      // mip 0 only (for rendering into); == view when there is one level
  VkFormat format = VK_FORMAT_UNDEFINED;
  VkExtent2D extent{};
  uint32_t mips = 1;
};

struct Buffer {
  VkBuffer buffer = VK_NULL_HANDLE;
  VmaAllocation alloc = nullptr;
  void* mapped = nullptr;  // persistently mapped (host visible)
  VkDeviceSize size = 0;
};

Image create_image(Context& c, VkExtent2D extent, VkFormat format, VkImageUsageFlags usage, uint32_t mips = 1);
void destroy_image(Context& c, Image& img);

enum class BufferKind { Upload, Readback };  // host-writable (uniforms) / host-readable (copies from the GPU)
Buffer create_buffer(Context& c, VkDeviceSize size, VkBufferUsageFlags usage, BufferKind kind);
void destroy_buffer(Context& c, Buffer& b);

// whole-image barrier between layouts. Deliberately coarse (all commands, all memory access): correct first, tuned later with measurements.
void transition(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to, uint32_t base_mip = 0, uint32_t levels = 1, uint32_t base_layer = 0, uint32_t layers = 1);

}  // namespace ohop::gfx
