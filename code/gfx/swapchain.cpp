#include "swapchain.hpp"

#include <VkBootstrap.h>

#include <cstdio>
#include <cstdlib>

#include "renderer.hpp"

namespace ohop::gfx {

void Swapchain::destroy_views() {
  for (VkImageView v : views) vkDestroyImageView(c_.device, v, nullptr);
  views.clear();
  images.clear();
}

void Swapchain::create(uint32_t width, uint32_t height) {
  VK_CHECK(vkDeviceWaitIdle(c_.device));
  VkBool32 present_ok = VK_FALSE;
  VK_CHECK(vkGetPhysicalDeviceSurfaceSupportKHR(c_.phys, c_.qfam, c_.surface, &present_ok));
  if (!present_ok) throw std::runtime_error("the graphics queue family cannot present to this surface");

  uint32_t nf = 0;
  VK_CHECK(vkGetPhysicalDeviceSurfaceFormatsKHR(c_.phys, c_.surface, &nf, nullptr));
  std::vector<VkSurfaceFormatKHR> offered(nf);
  VK_CHECK(vkGetPhysicalDeviceSurfaceFormatsKHR(c_.phys, c_.surface, &nf, offered.data()));
  hdr_offered = false;
  for (const VkSurfaceFormatKHR& f : offered) hdr_offered |= f.format == Renderer::kHdr10WindowFormat && f.colorSpace == VK_COLOR_SPACE_HDR10_ST2084_EXT;
  static bool listed = false;
  if (!listed && std::getenv("OHOP_VERBOSE")) {
    listed = true;
    std::fprintf(stderr, "[swapchain] surface formats (format, colour space):");
    for (const VkSurfaceFormatKHR& f : offered) std::fprintf(stderr, " (%d, %d)", int(f.format), int(f.colorSpace));
    std::fprintf(stderr, "\n[swapchain] VK_EXT_swapchain_colorspace %s, VK_EXT_hdr_metadata %s\n", c_.swapchain_colorspace ? "on" : "absent", c_.hdr_metadata ? "on" : "absent");
  }
  const bool hdr10 = want_hdr && hdr_offered;
  const VkSurfaceFormatKHR want{hdr10 ? Renderer::kHdr10WindowFormat : Renderer::kLdrFormat, hdr10 ? VK_COLOR_SPACE_HDR10_ST2084_EXT : VK_COLOR_SPACE_SRGB_NONLINEAR_KHR};

  vkb::SwapchainBuilder b(c_.phys, c_.device, c_.surface, c_.qfam, c_.qfam);
  b.set_desired_format(want)
      .set_desired_present_mode(mode_)
      .set_desired_extent(width, height)
      .set_image_usage_flags(VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT)  // TRANSFER_SRC: --window-shot
      .set_old_swapchain(handle);
  auto sc = b.build();
  if (!sc) throw std::runtime_error("swapchain: " + sc.error().message());
  if (sc->image_format != want.format || sc->color_space != want.colorSpace) {
    vkb::destroy_swapchain(*sc);
    throw std::runtime_error(hdr10 ? "swapchain: HDR10 (A2B10G10R10, ST 2084) was offered but not granted" : "swapchain: the display does not offer B8G8R8A8_UNORM in sRGB");
  }

  destroy_views();
  if (handle) vkDestroySwapchainKHR(c_.device, handle, nullptr);
  handle = sc->swapchain;
  extent = sc->extent;
  format = want.format;
  color_space = want.colorSpace;
  images = *sc->get_images();
  for (VkImage img : images) {
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = img;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = format;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImageView v;
    VK_CHECK(vkCreateImageView(c_.device, &vi, nullptr, &v));
    views.push_back(v);
  }
  if (meta_max_ > 0) set_hdr_metadata(meta_max_, meta_fall_);  // a new swapchain starts without metadata
}

void Swapchain::set_hdr_metadata(float max_nits, float frame_average_nits) {
  meta_max_ = max_nits;
  meta_fall_ = frame_average_nits;
  if (!hdr() || !c_.hdr_metadata || !handle) return;
  VkHdrMetadataEXT m{VK_STRUCTURE_TYPE_HDR_METADATA_EXT};
  m.displayPrimaryRed = {0.708f, 0.292f};  // ITU-R BT.2020
  m.displayPrimaryGreen = {0.170f, 0.797f};
  m.displayPrimaryBlue = {0.131f, 0.046f};
  m.whitePoint = {0.3127f, 0.3290f};  // D65
  m.maxLuminance = max_nits;
  m.minLuminance = 0.0f;  // space is black
  m.maxContentLightLevel = max_nits;
  m.maxFrameAverageLightLevel = frame_average_nits;
  vkSetHdrMetadataEXT(c_.device, 1, &handle, &m);
}

Swapchain::~Swapchain() {
  vkDeviceWaitIdle(c_.device);
  destroy_views();
  if (handle) vkDestroySwapchainKHR(c_.device, handle, nullptr);
}

}  // namespace ohop::gfx
