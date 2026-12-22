#include "offscreen.hpp"

#include <cstring>

#include "ohop/half.hpp"

namespace ohop::gfx {

Offscreen::~Offscreen() {
  vkDeviceWaitIdle(c_.device);
  destroy_image(c_, hdr_);
  destroy_image(c_, ldr_);
  destroy_image(c_, ui_);
  destroy_buffer(c_, hdr_buf_);
  destroy_buffer(c_, ldr_buf_);
}

void Offscreen::set_ui(const std::vector<uint8_t>& rgba, int w, int h) {
  vkDeviceWaitIdle(c_.device);
  r_.bind_ui(VK_NULL_HANDLE);
  destroy_image(c_, ui_);
  if (rgba.empty()) return;
  ui_ = create_image(c_, {uint32_t(w), uint32_t(h)}, Renderer::kLdrFormat, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
  Buffer stage = create_buffer(c_, VkDeviceSize(w) * h * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, BufferKind::Upload);
  uint8_t* dst = static_cast<uint8_t*>(stage.mapped);
  for (size_t i = 0; i < size_t(w) * h * 4; i += 4) {  // RGBA -> B8G8R8A8
    dst[i] = rgba[i + 2]; dst[i + 1] = rgba[i + 1]; dst[i + 2] = rgba[i]; dst[i + 3] = rgba[i + 3];
  }
  vmaFlushAllocation(c_.vma, stage.alloc, 0, VK_WHOLE_SIZE);
  c_.submit_now([&](VkCommandBuffer cmd) {
    transition(cmd, ui_.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    const VkBufferImageCopy region{0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {uint32_t(w), uint32_t(h), 1}};
    vkCmdCopyBufferToImage(cmd, stage.buffer, ui_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    transition(cmd, ui_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
  });
  destroy_buffer(c_, stage);
  r_.bind_ui(ui_.view);
}

Shot Offscreen::render(const SceneParams& p, const PostParams& post, int w, int h) {
  const VkExtent2D ext{uint32_t(w), uint32_t(h)};
  const VkFormat want = post.mode > 1.5f ? Renderer::kHdr10WindowFormat : post.mode > 0.5f ? Renderer::kHdr10Format : Renderer::kLdrFormat;
  const bool want16 = want == Renderer::kHdr10Format;
  if (hdr_.extent.width != ext.width || hdr_.extent.height != ext.height || want != ldr_format_) {
    vkDeviceWaitIdle(c_.device);
    destroy_image(c_, hdr_);
    destroy_image(c_, ldr_);
    destroy_buffer(c_, hdr_buf_);
    destroy_buffer(c_, ldr_buf_);
    ldr_format_ = want;
    hdr_ = create_image(c_, ext, Renderer::kHdrFormat,
                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, Renderer::hdr_mips(ext.width, ext.height));
    ldr_ = create_image(c_, ext, want, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    hdr_buf_ = create_buffer(c_, VkDeviceSize(w) * h * 8, VK_BUFFER_USAGE_TRANSFER_DST_BIT, BufferKind::Readback);
    ldr_buf_ = create_buffer(c_, VkDeviceSize(w) * h * (want16 ? 8 : 4), VK_BUFFER_USAGE_TRANSFER_DST_BIT, BufferKind::Readback);
    r_.bind_hdr(hdr_.view);
  }
  c_.submit_now([&](VkCommandBuffer cmd) {
    r_.record(cmd, 0, p, post, hdr_, ldr_.image, ldr_.view, want);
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
  if (want == Renderer::kHdr10WindowFormat) {
    s.ldr10.resize(size_t(w) * h);
    std::memcpy(s.ldr10.data(), ldr_buf_.mapped, size_t(w) * h * 4);
    return s;
  }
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
