#include "swapchain.hpp"

#include <VkBootstrap.h>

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

  vkb::SwapchainBuilder b(c_.phys, c_.device, c_.surface, c_.qfam, c_.qfam);
  b.set_desired_format({Renderer::kLdrFormat, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR})
      .set_desired_present_mode(mode_)
      .set_desired_extent(width, height)
      .set_image_usage_flags(VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT)  // TRANSFER_SRC: --window-shot
      .set_old_swapchain(handle);
  auto sc = b.build();
  if (!sc) throw std::runtime_error("swapchain: " + sc.error().message());
  if (sc->image_format != Renderer::kLdrFormat) throw std::runtime_error("swapchain: the display does not offer B8G8R8A8_UNORM");

  destroy_views();
  if (handle) vkDestroySwapchainKHR(c_.device, handle, nullptr);
  handle = sc->swapchain;
  extent = sc->extent;
  images = *sc->get_images();
  for (VkImage img : images) {
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = img;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = Renderer::kLdrFormat;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImageView v;
    VK_CHECK(vkCreateImageView(c_.device, &vi, nullptr, &v));
    views.push_back(v);
  }
}

Swapchain::~Swapchain() {
  vkDeviceWaitIdle(c_.device);
  destroy_views();
  if (handle) vkDestroySwapchainKHR(c_.device, handle, nullptr);
}

}  // namespace ohop::gfx
