#pragma once
#include <vector>

#include "context.hpp"

namespace ohop::gfx {

// Swapchain in Renderer::kLdrFormat (B8G8R8A8_UNORM); FIFO (vsync) by default, MAILBOX (never waits for the compositor) on request. create() can be called again with a new size: the old one is replaced.
class Swapchain {
 public:
  explicit Swapchain(Context& c, VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR) : c_(c), mode_(mode) {}
  ~Swapchain();
  Swapchain(const Swapchain&) = delete;
  Swapchain& operator=(const Swapchain&) = delete;

  void create(uint32_t width, uint32_t height);  // waits for the GPU to be idle

  VkSwapchainKHR handle = VK_NULL_HANDLE;
  VkExtent2D extent{};
  std::vector<VkImage> images;
  std::vector<VkImageView> views;

 private:
  void destroy_views();
  Context& c_;
  VkPresentModeKHR mode_;
};

}  // namespace ohop::gfx
