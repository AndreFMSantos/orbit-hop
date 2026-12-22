#pragma once
// Instance, physical/logical device, one graphics queue, allocator, command pool. Headless (no surface) or with a GLFW window.
#include "vk.hpp"

struct GLFWwindow;

namespace ohop::gfx {

struct ContextOptions {
  bool validate = false;   // validation layers + synchronization validation; errors are counted (see validation_errors())
  GLFWwindow* window = nullptr;  // null = headless
};

// number of validation ERROR messages since the last reset (warnings are printed and counted separately)
int validation_errors();
int validation_warnings();
void reset_validation_counters();

struct Context {
  VkInstance instance = VK_NULL_HANDLE;
  VkDebugUtilsMessengerEXT messenger = VK_NULL_HANDLE;
  VkSurfaceKHR surface = VK_NULL_HANDLE;
  VkPhysicalDevice phys = VK_NULL_HANDLE;
  VkDevice device = VK_NULL_HANDLE;
  VkQueue queue = VK_NULL_HANDLE;
  uint32_t qfam = 0;
  VmaAllocator vma = nullptr;
  VkCommandPool pool = VK_NULL_HANDLE;
  VkPhysicalDeviceProperties props{};
  float max_anisotropy = 1.0f;
  bool validating = false;
  bool swapchain_colorspace = false;  // VK_EXT_swapchain_colorspace (instance): surfaces may offer HDR10 and other colour spaces
  bool hdr_metadata = false;          // VK_EXT_hdr_metadata (device): the swapchain can tell the compositor the content's light levels

  explicit Context(const ContextOptions& opt);
  ~Context();
  Context(const Context&) = delete;
  Context& operator=(const Context&) = delete;

  // record and submit a one-time command buffer, wait for it (setup, uploads, readbacks)
  template <class F>
  void submit_now(F&& record) {
    VkCommandBuffer cmd = begin_now();
    record(cmd);
    end_now(cmd);
  }

 private:
  VkCommandBuffer begin_now();
  void end_now(VkCommandBuffer cmd);
};

}  // namespace ohop::gfx
