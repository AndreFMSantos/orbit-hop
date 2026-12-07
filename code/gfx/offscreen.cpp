#include "offscreen.hpp"

#include <cstring>

#include "ohop/half.hpp"

namespace ohop::gfx {

Offscreen::~Offscreen() {
  vkDeviceWaitIdle(c_.device);
  destroy_image(c_, hdr_);
  destroy_image(c_, ldr_);
  destroy_buffer(c_, hdr_buf_);
  destroy_buffer(c_, ldr_buf_);
}

Shot Offscreen::render(const SceneParams& p, const PostParams& post, int w, int h) {
  const VkExtent2D ext{uint32_t(w), uint32_t(h)};
  const bool want16 = post.mode > 0.5f;
  if (hdr_.extent.width != ext.width || hdr_.extent.height != ext.height || want16 != ldr_is16_) {
    vkDeviceWaitIdle(c_.device);
    destroy_image(c_, hdr_);
    destroy_image(c_, ldr_);
    destroy_buffer(c_, hdr_buf_);
    destroy_buffer(c_, ldr_buf_);
    ldr_is16_ = want16;
    hdr_ = create_image(c_, ext, Renderer::kHdrFormat,
                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, Renderer::hdr_mips(ext.width, ext.height));
    ldr_ = create_image(c_, ext, want16 ? Renderer::kHdr10Format : Renderer::kLdrFormat, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    hdr_buf_ = create_buffer(c_, VkDeviceSize(w) * h * 8, VK_BUFFER_USAGE_TRANSFER_DST_BIT, BufferKind::Readback);
    ldr_buf_ = create_buffer(c_, VkDeviceSize(w) * h * (want16 ? 8 : 4), VK_BUFFER_USAGE_TRANSFER_DST_BIT, BufferKind::Readback);
    r_.bind_hdr(hdr_.view);
  }
  c_.submit_now([&](VkCommandBuffer cmd) {
    r_.record(cmd, 0, p, post, hdr_, ldr_.image, ldr_.view, want16 ? Renderer::kHdr10Format : Renderer::kLdrFormat);
    transition(cmd, hdr_.image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    transition(cmd, ldr_.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    const VkBufferImageCopy region{0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {ext.width, ext.height, 1}};
    vkCmdCopyImageToBuffer(cmd, hdr_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, hdr_buf_.buffer, 1, &region);
    vkCmdCopyImageToBuffer(cmd, ldr_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, ldr_buf_.buffer, 1, &region);
  });
  vmaInvalidateAllocation(c_.vma, hdr_buf_.alloc, 0, VK_WHOLE_SIZE);
  vmaInvalidateAllocation(c_.vma, ldr_buf_.alloc, 0, VK_WHOLE_SIZE);

  Shot s;
  s.w = w;
  s.h = h;
  s.timings = r_.timings(0);
  const size_t n = size_t(w) * h * 4;
  s.hdr.resize(n);
  const uint16_t* hp = static_cast<const uint16_t*>(hdr_buf_.mapped);
  for (size_t i = 0; i < n; ++i) s.hdr[i] = half_to_float(hp[i]);
  if (want16) {
    s.ldr16.resize(n);
    std::memcpy(s.ldr16.data(), ldr_buf_.mapped, n * 2);
    return s;
  }
  s.ldr.resize(n);
  const uint8_t* lp = static_cast<const uint8_t*>(ldr_buf_.mapped);
  for (size_t i = 0; i < n; i += 4) {  // B8G8R8A8 -> RGBA
    s.ldr[i] = lp[i + 2];
    s.ldr[i + 1] = lp[i + 1];
    s.ldr[i + 2] = lp[i];
    s.ldr[i + 3] = lp[i + 3];
  }
  return s;
}

}  // namespace ohop::gfx
