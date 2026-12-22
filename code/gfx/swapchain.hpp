#pragma once
#include <vector>

#include "context.hpp"

namespace ohop::gfx {

// Swapchain for the window. SDR: Renderer::kLdrFormat (B8G8R8A8_UNORM) in sRGB. HDR10 (want_hdr, when the surface offers it):
// Renderer::kHdr10WindowFormat (A2B10G10R10_UNORM) in VK_COLOR_SPACE_HDR10_ST2084_EXT, i.e. the shader writes PQ code values for BT.2020 primaries.
// FIFO (vsync) by default, MAILBOX (never waits for the compositor) on request. create() can be called again: the old swapchain is replaced.
class Swapchain {
 public:
  explicit Swapchain(Context& c, VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR) : c_(c), mode_(mode) {}
  ~Swapchain();
  Swapchain(const Swapchain&) = delete;
  Swapchain& operator=(const Swapchain&) = delete;

  void create(uint32_t width, uint32_t height);  // waits for the GPU to be idle; honours want_hdr

  // the content's light levels for the compositor (VK_EXT_hdr_metadata; no-op in SDR or without the extension). Mastering display = BT.2020 primaries, D65.
  void set_hdr_metadata(float max_nits, float frame_average_nits);

  bool want_hdr = false;     // ask for HDR10 at the next create()
  bool hdr_offered = false;  // the surface offers A2B10G10R10 in HDR10_ST2084 (known after create())
  bool hdr() const { return format != VK_FORMAT_UNDEFINED && color_space == VK_COLOR_SPACE_HDR10_ST2084_EXT; }

  VkSwapchainKHR handle = VK_NULL_HANDLE;
  VkExtent2D extent{};
  VkFormat format = VK_FORMAT_UNDEFINED;
  VkColorSpaceKHR color_space = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
  std::vector<VkImage> images;
  std::vector<VkImageView> views;

 private:
  void destroy_views();
  Context& c_;
  VkPresentModeKHR mode_;
  float meta_max_ = 0, meta_fall_ = 0;
};

}  // namespace ohop::gfx
