#pragma once
// Vulkan loading (volk) + memory allocator (VMA). Include this instead of <vulkan/vulkan.h>.
#include <volk.h>

#include <stdexcept>
#include <string>

#include <vk_mem_alloc.h>

#define VK_CHECK(x)                                                                                           \
  do {                                                                                                        \
    const VkResult vk_r_ = (x);                                                                               \
    if (vk_r_ != VK_SUCCESS) throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) + ": " #x " = " + std::to_string(int(vk_r_))); \
  } while (0)
