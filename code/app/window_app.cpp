#include "window_app.hpp"

#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_vulkan.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>

#include "gfx/renderer.hpp"
#include "ohop/png.hpp"
#include "ohop/pq.hpp"
#include "gfx/swapchain.hpp"
#include "overlay.hpp"
#include "cloud_loader.hpp"
#include "sky_loader.hpp"
#include "tle_loader.hpp"
#include "ui.hpp"
#include "ui_theme.hpp"
#include "surface_loader.hpp"

namespace ohop {
namespace {

using namespace gfx;

struct Slot {
  VkCommandBuffer cmd = VK_NULL_HANDLE;
  VkFence fence = VK_NULL_HANDLE;
  VkSemaphore acquire = VK_NULL_HANDLE;
};

struct Input {
  double scroll = 0;
};

class App {
 public:
  explicit App(const WindowOptions& o) : o_(o), s_(o.session) {
    if (!glfwInit()) throw std::runtime_error("glfwInit failed (is a display available?)");
    if (!glfwVulkanSupported()) throw std::runtime_error("GLFW reports no Vulkan support");
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    win_ = glfwCreateWindow(o.width, o.height, "orbit-hop", nullptr, nullptr);
    if (!win_) throw std::runtime_error("cannot create the window");
    glfwSetWindowUserPointer(win_, &input_);
    glfwSetScrollCallback(win_, [](GLFWwindow* w, double, double dy) { static_cast<Input*>(glfwGetWindowUserPointer(w))->scroll += dy; });

    ctx_ = std::make_unique<Context>(ContextOptions{.validate = o.validate, .window = win_});
    sc_ = std::make_unique<Swapchain>(*ctx_, (o.mailbox || !o.shot_path.empty()) ? VK_PRESENT_MODE_MAILBOX_KHR : VK_PRESENT_MODE_FIFO_KHR);
    sc_->want_hdr = o.hdr10;
    ui_.hdr = o.hdr10;
    ui_.hdr_peak = o.hdr_peak;
    sc_->set_hdr_metadata(ui_.hdr_peak, ui_.hdr_paper);
    int fw, fh;
    glfwGetFramebufferSize(win_, &fw, &fh);
    if (o.force_w > 0 && o.force_h > 0) { fw = o.force_w; fh = o.force_h; }  // layout checks: a size of our choosing, whatever the compositor does to the window
    sc_->create(uint32_t(std::max(fw, 1)), uint32_t(std::max(fh, 1)));
    if (o.hdr10) std::printf(sc_->hdr() ? "HDR10 output: A2B10G10R10 in ST 2084 (PQ, BT.2020), peak %.0f nits\n" : "HDR10 output: not offered by this display or driver, using SDR (peak %.0f nits ignored)\n", double(o.hdr_peak));
    r_ = std::make_unique<Renderer>(*ctx_, o.shader_dir);
    if (o.sky) {
      sky::Skymap map;
      if (try_load_sky(map)) { r_->set_sky(map); s_.sky_texel_angle = r_->sky_texel_angle(); }
    }
    make_targets();

    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = ctx_->pool;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    for (Slot& s : slots_) {
      VK_CHECK(vkAllocateCommandBuffers(ctx_->device, &ai, &s.cmd));
      VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
      fi.flags = VK_FENCE_CREATE_SIGNALED_BIT;
      VK_CHECK(vkCreateFence(ctx_->device, &fi, nullptr, &s.fence));
      VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
      VK_CHECK(vkCreateSemaphore(ctx_->device, &si, nullptr, &s.acquire));
    }
    make_present_semaphores();
    init_imgui();
    if (o.shot_path.empty()) {
      start_tle_refresh_async();
      start_cloud_refresh_async();
    }
  }

  ~App() {
    if (ctx_) vkDeviceWaitIdle(ctx_->device);
    if (imgui_ready_) {
      ImGui_ImplVulkan_Shutdown();
      ImGui_ImplGlfw_Shutdown();
      ImGui::DestroyContext();
    }
    if (ctx_) {
      for (Slot& s : slots_) {
        vkDestroyFence(ctx_->device, s.fence, nullptr);
        vkDestroySemaphore(ctx_->device, s.acquire, nullptr);
      }
      destroy_present_semaphores();
      destroy_image(*ctx_, hdr_);
      destroy_image(*ctx_, ui_img_);
    }
    r_.reset();
    sc_.reset();
    ctx_.reset();
    if (win_) glfwDestroyWindow(win_);
    glfwTerminate();
  }

  int run() { return o_.stress_resizes > 0 ? stress() : interactive(); }

 private:
  void make_targets() {
    destroy_image(*ctx_, hdr_);
    hdr_ = create_image(*ctx_, sc_->extent, Renderer::kHdrFormat, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                         Renderer::hdr_mips(sc_->extent.width, sc_->extent.height));
    r_->bind_hdr(hdr_.view);
    // HDR10: ImGui draws into its own RGBA8 image (premultiplied, sRGB-encoded), which the tone-map composites in linear light; SDR: straight onto the swapchain
    r_->bind_ui(VK_NULL_HANDLE);
    destroy_image(*ctx_, ui_img_);
    if (sc_->hdr()) {
      ui_img_ = create_image(*ctx_, sc_->extent, Renderer::kLdrFormat, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
      r_->bind_ui(ui_img_.view);
    }
  }
  void make_present_semaphores() {
    present_.resize(sc_->images.size());
    for (VkSemaphore& s : present_) {
      VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
      VK_CHECK(vkCreateSemaphore(ctx_->device, &si, nullptr, &s));
    }
  }
  void destroy_present_semaphores() {
    for (VkSemaphore s : present_) vkDestroySemaphore(ctx_->device, s, nullptr);
    present_.clear();
  }

  void init_imgui() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ui_init_fonts();
    ImGui_ImplGlfw_InitForVulkan(win_, true);
    ImGui_ImplVulkan_InitInfo ii{};
    ii.ApiVersion = VK_API_VERSION_1_3;
    ii.Instance = ctx_->instance;
    ii.PhysicalDevice = ctx_->phys;
    ii.Device = ctx_->device;
    ii.QueueFamily = ctx_->qfam;
    ii.Queue = ctx_->queue;
    ii.DescriptorPoolSize = 16;
    ii.MinImageCount = 2;
    ii.ImageCount = uint32_t(sc_->images.size());
    ii.UseDynamicRendering = true;
    ii.MinAllocationSize = 1024 * 1024;
    static const VkFormat fmt = Renderer::kLdrFormat;
    ii.PipelineInfoMain.PipelineRenderingCreateInfo = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    ii.PipelineInfoMain.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
    ii.PipelineInfoMain.PipelineRenderingCreateInfo.pColorAttachmentFormats = &fmt;
    if (!ImGui_ImplVulkan_Init(&ii)) throw std::runtime_error("ImGui Vulkan backend failed to initialise");
    imgui_ready_ = true;
  }

  // --ui NAME (with --window-shot): open a panel, or begin a hop, so that it can be photographed
  void apply_ui_open() {
    // "hop,advanced": several names at once (the panels that can be open together)
    std::string u = o_.ui_open;
    if (u.empty()) return;
    if (const size_t comma = u.find(','); comma != std::string::npos) {
      const std::string rest = u.substr(comma + 1);
      u.resize(comma);
      if (rest.find("advanced") != std::string::npos) ui_.advanced = true;
    }
    ui_.hint_visible = u == "hint";
    if (u == "advanced") ui_.advanced = true;
    if (u == "keys") { ui_.advanced = true; ui_.keys_open = true; }
    const double aspect = double(sc_->extent.width) / std::max(1u, sc_->extent.height);
    if (u == "pending") {  // a trip asked for from far away: "moving into position"
      ui_set_destination(ui_, s_, ui_default_destination(s_));
      s_.go_to(views::View::System, aspect, true);
      s_.start_hop(ui_.dest);
      for (int i = 0; i < 20; ++i) s_.tick(1.0 / 60);
    }
    if (u == "whatif") { ui_.whatif_open = true; ui_.hint_visible = false; }
    if (u == "whatif-run" || u == "whatif-sun" || u == "whatif-io") {
      ui_.wi_body = bodies::find(u == "whatif-run" ? "jupiter" : u == "whatif-io" ? "io" : "sun");
      ui_.wi_factor = u == "whatif-sun" ? 0.5f : 100.0f;
      ui_start_whatif(ui_, s_, aspect);
      for (int i = 0; i < 900; ++i) s_.tick(1.0 / 60);  // let the transition finish and the orbits drift apart
    }
    if (u == "travel") { ui_set_destination(ui_, s_, ui_default_destination(s_)); ui_.travel_open = true; ui_.hint_visible = false; }
    if (u == "hop" || u == "hop-help") {
      ui_set_destination(ui_, s_, ui_default_destination(s_));
      s_.start_hop(ui_.dest);
      for (int i = 0; i < 6000 && s_.mode != Mode::Trip; ++i) s_.tick(1.0 / 60);
      if (s_.mode == Mode::Trip) { s_.trip_tau = 0.35 * s_.plan.prof.total_tau(); s_.tick(1.0 / 60); }
      ui_.explain_open = u == "hop-help";
      ui_.hop_seen = s_.hop_count;
    }
  }

  void recreate(uint32_t w, uint32_t h) {
    vkDeviceWaitIdle(ctx_->device);
    if (std::getenv("OHOP_VERBOSE")) std::fprintf(stderr, "[swapchain] recreate requested %ux%u (was %ux%u), frames so far %d\n", w, h, sc_->extent.width, sc_->extent.height, frames_);
    destroy_present_semaphores();
    sc_->create(w, h);
    if (std::getenv("OHOP_VERBOSE")) std::fprintf(stderr, "[swapchain] now %ux%u, %zu images\n", sc_->extent.width, sc_->extent.height, sc_->images.size());
    make_targets();
    make_present_semaphores();
    ++recreations_;
    if (sc_->hdr()) ++hdr_recreations_;
  }

  // upload the current body's texture when the body changed (a one-off hitch of a few hundred ms while the JPEG is decoded)
  void sync_surface() {
    const int want = s_.surface_body();
    const bool earth_changed = want >= 0 && bodies::catalogue()[size_t(want)].name == "earth" && earth_quality_ != s_.earth_quality;
    if (!o_.textures || (surf_body_ == want && !earth_changed)) return;
    surf_body_ = want;
    earth_quality_ = s_.earth_quality;
    apply_textures(bodies::catalogue()[size_t(want)].name, *r_, s_);
    if (bodies::catalogue()[size_t(want)].name == "earth") live_clouds_uploaded_ = false;
  }

  void sync_earth_clouds(bool force = false) {
    if (!o_.textures || s_.earth_cloud_strength == 0) return;
    const bool want_live = s_.live_clouds && has_live_clouds_file() && epoch_is_near_now(s_.epoch);
    if (!force && want_live == live_clouds_uploaded_) return;
    const int max_w = bodies::catalogue()[size_t(s_.surface_body())].name == "earth" ? std::min(kMaxTextureWidth, int(r_->max_texture_dim())) : 2048;
    if (upload_earth_clouds(*r_, s_, want_live, max_w)) {
      live_clouds_uploaded_ = s_.live_clouds_active;
      if (s_.live_clouds_active) std::fprintf(stderr, "clouds: using live satellite composite (%s)\n", s_.live_clouds_stamp.c_str());
      else std::fprintf(stderr, "clouds: using static map\n");
    }
  }

  float sc_x() const { return ImGui::GetIO().DisplayFramebufferScale.x; }
  void draw_overlay(int w, int h) {
    OverlayOptions opt = ui_.ov;
    opt.marker_px = float(views::kMarkerPx) * sc_x();  // sizes in ImGui units: scaled to framebuffer pixels like the text
    opt.char_px = ImGui::CalcTextSize("0123456789").x / 10.0f * sc_x();
    opt.line_px = ImGui::GetFontSize() * 1.35f * sc_x();
    const Overlay& ov = overlay_cache_.get(s_, w, h, opt);
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    const ImVec2 sc = ImGui::GetIO().DisplayFramebufferScale;  // framebuffer pixels per ImGui unit
    auto at = [&](float x, float y) { return ImVec2(x / sc.x, y / sc.y); };
    const float k = ui_.scale;
    for (const OverlayLine& l : ov.lines)
      for (size_t i = 1; i < l.pts.size(); ++i)
        if (l.pts[i - 1].ok && l.pts[i].ok) dl->AddLine(at(l.pts[i - 1].x, l.pts[i - 1].y), at(l.pts[i].x, l.pts[i].y), l.rgba, 1.0f);
    for (const OverlayLine& l : ov.paths)
      for (size_t i = 1; i < l.pts.size(); ++i)
        if (l.pts[i - 1].ok && l.pts[i].ok) dl->AddLine(at(l.pts[i - 1].x, l.pts[i - 1].y), at(l.pts[i].x, l.pts[i].y), l.rgba, 1.2f);
    for (const OverlayGhost& g : ov.ghosts) {  // what-if: where the body would really be, hollow, on the dashed line
      const ImVec2 c = at(g.x, g.y);
      dl->AddCircle(c, 5.0f * k, IM_COL32(0, 0, 0, 160), 16, 3.2f * k);
      dl->AddCircle(c, 5.0f * k, IM_COL32(255, 255, 255, 235), 16, 1.6f * k);
    }
    for (const OverlayProbe& p : ov.probes) {  // a diamond, so a probe is never taken for a body
      const ImVec2 c = at(p.x, p.y);
      const float r = 5.5f * k;
      const bool sel = p.probe == s_.probe_card;
      const ImU32 col = ui_theme::u32(sel ? ui_theme::kAccent : ui_theme::kText, 0.95f);
      if (!p.resolved) dl->AddQuad({c.x, c.y - r}, {c.x + r, c.y}, {c.x, c.y + r}, {c.x - r, c.y}, col, 1.3f * k);  // its model is drawn instead
      if (p.show_text) {
        const ImVec2 t = at(p.tx, p.ty + 1.0f), ts = ImGui::CalcTextSize(p.text.c_str());
        dl->AddRectFilled({t.x - 4 * k, t.y - 1 * k}, {t.x + ts.x + 4 * k, t.y + ts.y + 1 * k}, IM_COL32(4, 6, 10, 150), 4.0f * k);
        dl->AddText(t, col, p.text.c_str());
      }
    }
    for (const OverlayProbe& p : ov.sats) {
      const ImVec2 c = at(p.x, p.y);
      const float r = 5.5f * k;
      const bool sel = p.probe == s_.sat_card;
      const ImU32 col = sel ? ui_theme::u32(ui_theme::kAccent, 0.98f) : IM_COL32(112, 224, 255, 245);
      if (!p.resolved) dl->AddQuad({c.x, c.y - r}, {c.x + r, c.y}, {c.x, c.y + r}, {c.x - r, c.y}, col, 1.4f * k);
      if (p.show_text) {
        const ImVec2 t = at(p.tx, p.ty + 1.0f), ts = ImGui::CalcTextSize(p.text.c_str());
        dl->AddRectFilled({t.x - 4 * k, t.y - 1 * k}, {t.x + ts.x + 4 * k, t.y + ts.y + 1 * k}, IM_COL32(4, 6, 10, 150), 4.0f * k);
        dl->AddText(t, col, p.text.c_str());
      }
    }
    for (const OverlayProbe& p : ov.landmarks) {
      const ImVec2 c = at(p.x, p.y);
      const float r = 4.5f * k;
      const bool sel = p.probe == s_.landmark_card;
      const ImU32 col = sel ? ui_theme::u32(ui_theme::kAccent, 0.98f) : IM_COL32(144, 240, 128, 245);
      dl->AddCircleFilled(c, 2.2f * k, col, 12);
      dl->AddCircle(c, r, col, 16, 1.3f * k);
      if (p.show_text) {
        const ImVec2 t = at(p.tx, p.ty + 1.0f), ts = ImGui::CalcTextSize(p.text.c_str());
        dl->AddRectFilled({t.x - 4 * k, t.y - 1 * k}, {t.x + ts.x + 4 * k, t.y + ts.y + 1 * k}, IM_COL32(4, 6, 10, 150), 4.0f * k);
        dl->AddText(t, col, p.text.c_str());
      }
    }
    for (const OverlayLabel& l : ov.labels) {
      if (!l.marker && !l.show_text) continue;
      const bool sel = l.body == s_.body;
      const ImU32 col = ui_theme::u32(sel ? ui_theme::kAccent : ui_theme::kText, sel ? 1.0f : 0.9f);
      const ImVec2 c = at(l.x, l.y);
      if (l.marker) dl->AddCircle(c, 5.0f * k, col, 16, 1.2f * k);  // fixed size: the body is under 4 px
      if (l.show_text) {
        const ImVec2 t = l.tw > 0 ? at(l.tx, l.ty + 1.0f) : ImVec2(c.x + 8 * k, c.y - 6 * k);  // the overlay placed it on a free side of the marker
        const ImVec2 ts = ImGui::CalcTextSize(l.text.c_str());  // a dark backing: legible over a glare as well as over the sky
        dl->AddRectFilled({t.x - 4 * k, t.y - 1 * k}, {t.x + ts.x + 4 * k, t.y + ts.y + 1 * k}, IM_COL32(4, 6, 10, 150), 4.0f * k);
        dl->AddText(t, col, l.text.c_str());
      }
    }
  }

  enum class Frame { Drawn, OutOfDate, Skipped };
  static bool verbose() { static const bool v = std::getenv("OHOP_VERBOSE") != nullptr; return v; }

  // One frame. OutOfDate: the swapchain must be recreated (nothing drawn). Skipped: the presentation engine did not hand back an image in time
  // (e.g. a window the compositor does not show gets no frame callbacks): never block forever, so the event loop keeps running.
  Frame draw_frame() {
    constexpr uint64_t kWaitNs = 250'000'000;
    Slot& f = slots_[slot_];
    const VkResult fr = vkWaitForFences(ctx_->device, 1, &f.fence, VK_TRUE, kWaitNs);
    if (fr == VK_TIMEOUT) { if (verbose()) std::fprintf(stderr, "[frame %d] fence wait timed out (slot %d)\n", frames_, slot_); return Frame::Skipped; }
    VK_CHECK(fr);
    if (frames_ >= Renderer::kSlots) timings_ = r_->timings(slot_);  // this slot's previous frame has finished

    uint32_t idx = 0;
    const VkResult ar = vkAcquireNextImageKHR(ctx_->device, sc_->handle, kWaitNs, f.acquire, VK_NULL_HANDLE, &idx);
    if (ar == VK_TIMEOUT || ar == VK_NOT_READY) { if (verbose()) std::fprintf(stderr, "[frame %d] acquire timed out\n", frames_); return Frame::Skipped; }
    if (ar == VK_ERROR_OUT_OF_DATE_KHR) return Frame::OutOfDate;
    if (ar != VK_SUCCESS && ar != VK_SUBOPTIMAL_KHR) throw std::runtime_error("vkAcquireNextImageKHR failed: " + std::to_string(int(ar)));
    VK_CHECK(vkResetFences(ctx_->device, 1, &f.fence));

    {  // the UI is laid out in ImGui units (window units); a forced size (layout checks) is rendered at scale 1
      const bool forced = o_.force_w > 0 && o_.force_h > 0;
      int ww = 1, wh = 1;
      glfwGetWindowSize(win_, &ww, &wh);
      float cx = 1, cy = 1;
      glfwGetWindowContentScale(win_, &cx, &cy);
      const float dw = forced ? float(sc_->extent.width) : float(ww), dh = forced ? float(sc_->extent.height) : float(wh);
      ui_prepare(ui_, dw, dh, o_.content_scale > 0 ? o_.content_scale : (forced ? 1.0f : (float(sc_->extent.width) / std::max(1, ww) > 1.01f ? 1.0f : cx)));
    }
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    if (o_.force_w > 0 && o_.force_h > 0) {
      ImGui::GetIO().DisplaySize = {float(sc_->extent.width), float(sc_->extent.height)};
      ImGui::GetIO().DisplayFramebufferScale = {1.0f, 1.0f};
    }
    ImGui::NewFrame();
    if (o_.stress_resizes == 0) {
      UiStats us;
      us.frame_ms = float(frame_ms_); us.scene_ms = float(timings_.scene_ms); us.tonemap_ms = float(timings_.tonemap_ms);
      us.device = ctx_->props.deviceName; us.width = int(sc_->extent.width); us.height = int(sc_->extent.height); us.recreations = recreations_;
      ui_update(ui_, s_, std::min(0.1, ui_dt_));
      draw_ui(ui_, s_, us);
      ImGui::PushFont(ui_.font, 0.0f);
      draw_overlay(int(sc_->extent.width), int(sc_->extent.height));
      ImGui::PopFont();
      if (o_.shot_path.size() && frames_ == 9) { const std::string e = ui_check_layout(ui_, ImGui::GetIO().DisplaySize.x, ImGui::GetIO().DisplaySize.y); std::printf("layout %.0fx%.0f scale %.2f: %s\n", ImGui::GetIO().DisplaySize.x, ImGui::GetIO().DisplaySize.y, ui_.scale, e.empty() ? "ok" : e.c_str()); if (!e.empty()) layout_fail_ = true; }
    }
    ImGui::Render();

    const int w = int(sc_->extent.width), h = int(sc_->extent.height);
    const Scene scene = s_.scene(w, h);
    const SceneParams& p = scene.params;

    VK_CHECK(vkResetCommandBuffer(f.cmd, 0));
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    VK_CHECK(vkBeginCommandBuffer(f.cmd, &bi));
    PostParams post;
    post.exposure = scene.exposure;
    post.bloom = ui_.bloom;
    const bool hdr = sc_->hdr();
    auto draw_imgui = [&](VkImageView target, bool clear) {
      VkRenderingAttachmentInfo a{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
      a.imageView = target;
      a.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
      a.loadOp = clear ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
      a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
      a.clearValue.color = {{0.0f, 0.0f, 0.0f, 0.0f}};  // transparent: the scene shows through where nothing is drawn
      VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
      ri.renderArea = {{0, 0}, sc_->extent};
      ri.layerCount = 1;
      ri.colorAttachmentCount = 1;
      ri.pColorAttachments = &a;
      vkCmdBeginRendering(f.cmd, &ri);
      ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), f.cmd);
      vkCmdEndRendering(f.cmd);
    };
    if (hdr) {  // UI first, into its own image; then the tone-map writes PQ into the swapchain with the UI composited
      post.mode = 2.0f;
      post.paper_white = ui_.hdr_paper;
      post.peak = ui_.hdr_peak;
      post.ui_white = ui_.hdr_ui_white;
      transition(f.cmd, ui_img_.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
      draw_imgui(ui_img_.view, true);
      transition(f.cmd, ui_img_.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
      r_->record(f.cmd, slot_, p, post, hdr_, sc_->images[idx], sc_->views[idx], sc_->format);  // leaves the swapchain image in COLOR_ATTACHMENT
    } else {
      r_->record(f.cmd, slot_, p, post, hdr_, sc_->images[idx], sc_->views[idx]);  // leaves the swapchain image in COLOR_ATTACHMENT
      draw_imgui(sc_->views[idx], false);
    }
    Buffer grab;
    const bool scripted = !o_.shot_path.empty() && frames_ == 10;
    const bool capture = scripted || !pending_shot_.empty();
    if (capture) {  // copy what is about to be presented (scene + UI) to a host buffer
      grab = create_buffer(*ctx_, VkDeviceSize(sc_->extent.width) * sc_->extent.height * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, BufferKind::Readback);
      transition(f.cmd, sc_->images[idx], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
      const VkBufferImageCopy region{0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {sc_->extent.width, sc_->extent.height, 1}};
      vkCmdCopyImageToBuffer(f.cmd, sc_->images[idx], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, grab.buffer, 1, &region);
      transition(f.cmd, sc_->images[idx], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    } else {
      transition(f.cmd, sc_->images[idx], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    }
    VK_CHECK(vkEndCommandBuffer(f.cmd));

    VkSemaphoreSubmitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    wait.semaphore = f.acquire;
    wait.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSemaphoreSubmitInfo sig{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    sig.semaphore = present_[idx];
    sig.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    VkCommandBufferSubmitInfo ci{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    ci.commandBuffer = f.cmd;
    VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    si.waitSemaphoreInfoCount = 1;
    si.pWaitSemaphoreInfos = &wait;
    si.commandBufferInfoCount = 1;
    si.pCommandBufferInfos = &ci;
    si.signalSemaphoreInfoCount = 1;
    si.pSignalSemaphoreInfos = &sig;
    VK_CHECK(vkQueueSubmit2(ctx_->queue, 1, &si, f.fence));

    VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    pi.waitSemaphoreCount = 1;
    pi.pWaitSemaphores = &present_[idx];
    pi.swapchainCount = 1;
    pi.pSwapchains = &sc_->handle;
    pi.pImageIndices = &idx;
    const VkResult pr = vkQueuePresentKHR(ctx_->queue, &pi);
    if (pr == VK_ERROR_OUT_OF_DATE_KHR || pr == VK_SUBOPTIMAL_KHR) stale_ = true;
    else if (pr != VK_SUCCESS) throw std::runtime_error("vkQueuePresentKHR failed: " + std::to_string(int(pr)));

    if (capture) {
      VK_CHECK(vkWaitForFences(ctx_->device, 1, &f.fence, VK_TRUE, UINT64_MAX));
      vmaInvalidateAllocation(ctx_->vma, grab.alloc, 0, VK_WHOLE_SIZE);
      const size_t n = size_t(w) * h;
      std::vector<uint8_t> rgb(n * 3);
      const uint8_t* src = static_cast<const uint8_t*>(grab.mapped);
      if (hdr) {  // PQ (BT.2020) -> an sRGB preview: the scene as the SDR window shows it; the UI white comes out at its nits over the reference white
        const uint32_t* px = static_cast<const uint32_t*>(grab.mapped);
        for (size_t i = 0; i < n; ++i) {
          const auto c = hdr10::preview_srgb8(px[i], ui_.hdr_paper);
          rgb[3 * i] = c[0]; rgb[3 * i + 1] = c[1]; rgb[3 * i + 2] = c[2];
        }
      } else {
        for (size_t i = 0; i < n; ++i) { rgb[3 * i] = src[4 * i + 2]; rgb[3 * i + 1] = src[4 * i + 1]; rgb[3 * i + 2] = src[4 * i]; }  // BGRA -> RGB
      }
      destroy_buffer(*ctx_, grab);
      const std::string path = scripted ? o_.shot_path : pending_shot_;
      pending_shot_.clear();
      if (!png::write_file(path, png::encode_rgb(uint32_t(w), uint32_t(h), rgb))) throw std::runtime_error("cannot write " + path);
      std::printf("%s: %dx%d window contents\n", path.c_str(), w, h);
      if (scripted) glfwSetWindowShouldClose(win_, GLFW_TRUE);
    }
    slot_ = (slot_ + 1) % Renderer::kSlots;
    ++frames_;
    if (verbose()) std::fprintf(stderr, "[frame %d] drawn, image %u, present result %d\n", frames_, idx, int(pr));
    return Frame::Drawn;
  }

#if defined(OHOP_GLSLC) && defined(OHOP_SHADER_SRC_DIR)
  // --watch-shaders: when a shader source is newer than its .spv, recompile with glslc and rebuild the pipelines; a failed compile keeps the old ones.
  void watch_shaders() {
    namespace fs = std::filesystem;
    bool changed = false;
    for (const char* name : {"fullscreen.vert", "scene.frag", "tonemap.frag"}) {
      const fs::path src = fs::path(OHOP_SHADER_SRC_DIR) / name, spv = fs::path(o_.shader_dir) / (std::string(name) + ".spv");
      std::error_code ec;
      if (!fs::exists(spv, ec) || fs::last_write_time(src, ec) <= fs::last_write_time(spv, ec)) continue;
      const std::string cmd = std::string(OHOP_GLSLC) + " --target-env=vulkan1.3 -O \"" + src.string() + "\" -o \"" + spv.string() + "\"";
      if (std::system(cmd.c_str()) != 0) { std::fprintf(stderr, "%s: compile error, keeping the previous shader\n", name); fs::last_write_time(spv, fs::file_time_type::clock::now(), ec); continue; }
      changed = true;
    }
    if (changed) std::fprintf(stderr, r_->reload_shaders() ? "shaders reloaded\n" : "shader reload failed, keeping the previous pipelines\n");
  }
#else
  void watch_shaders() {}
#endif

  int interactive() {
    using clock = std::chrono::steady_clock;
    auto last_watch = clock::now();
    auto last = clock::now(), last_tick = last;
    double mx = 0, my = 0;
    glfwGetCursorPos(win_, &mx, &my);
    while (!glfwWindowShouldClose(win_)) {
      glfwPollEvents();
      if (o_.watch_shaders && clock::now() - last_watch > std::chrono::milliseconds(500)) { watch_shaders(); last_watch = clock::now(); }
      const bool forced = o_.force_w > 0 && o_.force_h > 0;
      int fw, fh;
      glfwGetFramebufferSize(win_, &fw, &fh);
      if (fw == 0 || fh == 0) { glfwWaitEvents(); continue; }  // minimised
      if (ui_.hdr != sc_->want_hdr) { sc_->want_hdr = ui_.hdr; recreate(sc_->extent.width, sc_->extent.height); }  // the Advanced switch: a new swapchain in the other format
      if (ui_.hdr_peak != meta_peak_ || ui_.hdr_paper != meta_paper_) { meta_peak_ = ui_.hdr_peak; meta_paper_ = ui_.hdr_paper; sc_->set_hdr_metadata(meta_peak_, meta_paper_); }
      ui_.hdr_available = sc_->hdr_offered;
      ui_.hdr_active = sc_->hdr();
      if (!forced && (stale_ || uint32_t(fw) != sc_->extent.width || uint32_t(fh) != sc_->extent.height)) { recreate(uint32_t(fw), uint32_t(fh)); stale_ = false; }
      if (forced) stale_ = false;

      const auto tnow = clock::now();
      const double frame_dt = std::chrono::duration<double>(tnow - last_tick).count();
      double x, y;
      glfwGetCursorPos(win_, &x, &y);
      const bool focused = glfwGetWindowAttrib(win_, GLFW_FOCUSED) != 0;
      const bool trusted = guard_.accept(focused, frame_dt);  // no motion across a focus loss or a hitch: the cursor may have jumped
      // the cursor is in window units, the drag scale in framebuffer pixels: they differ with fractional scaling (Wayland)
      int ww = 1, wh = 1;
      glfwGetWindowSize(win_, &ww, &wh);
      const double sx = double(sc_->extent.width) / std::max(1, ww), sy = double(sc_->extent.height) / std::max(1, wh);
      const double dx = trusted ? (x - mx) * sx : 0.0, dy = trusted ? (y - my) * sy : 0.0;
      if (!trusted) s_.cancel_glide();
      mx = x; my = y;
      const bool ui = ImGui::GetIO().WantCaptureMouse || ui_covers(ui_, float(x), float(y));  // the window rects of the last frame cover the frame the pointer arrives in
      const bool lmb = focused && glfwGetMouseButton(win_, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS, rmb = focused && glfwGetMouseButton(win_, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
      if (!focused || !trusted) click_.cancel();  // focus lost with the button down, or a hitch: the cursor may have jumped, whatever follows is not a click
      click_.tol = views::kClickPx * sc_x();      // the same units as the markers: ImGui units scaled to framebuffer pixels
      if (lmb && !left_down_) { click_.press(x * sx, y * sy, ui); if (!ui) { left_down_ = true; s_.begin_drag(); } }
      if (left_down_ || click_.armed) click_.move(x * sx, y * sy);
      if (!lmb && (left_down_ || click_.armed || click_.wandered)) {  // a press and release under 4 px, not over the UI: select the body under the cursor
        const bool click = click_.release(x * sx, y * sy);
        if (left_down_) { left_down_ = false; s_.end_drag(); }
        if (click) ui_on_drag(ui_);
        if (click && s_.mode == Mode::Orbit) {
          const float r = float(views::kPickMinPx) * sc_x();
          const int lm = overlay_cache_.ov.pick_landmark(float(x * sx), float(y * sy), r);
          if (lm >= 0) {
            s_.select_landmark(lm);
          } else {
            const int sa = overlay_cache_.ov.pick_sat(float(x * sx), float(y * sy), r);
            if (sa >= 0) {
              s_.select_sat(sa);
            } else {
              const int pr = overlay_cache_.ov.pick_probe(float(x * sx), float(y * sy), r);
              if (pr >= 0) {
                s_.select_probe(pr);
              } else {
                const int hit = overlay_cache_.ov.pick(float(x * sx), float(y * sy), r);
                if (s_.riding() && (hit < 0 || hit == s_.body)) {
                  // riding along: the Earth below fills the view, a click on it is a look-around gesture; the card (with Leave) stays open
                } else if (hit >= 0) {
                  s_.select_framed(hit);
                } else {
                  s_.probe_card = -1; s_.sat_card = -1; s_.landmark_card = -1;
                }
              }
            }
          }
        }
      }
      if (rmb && !right_down_ && !ui) right_down_ = true;
      if (!rmb) right_down_ = false;
      const double look_k = std::max(0.002, s_.fov_deg * M_PI / 180 / 900.0) * (s_.invert_mouse ? -1.0 : 1.0);  // free look: ~ one pixel of view angle per pixel
      if ((left_down_ || right_down_) && (dx != 0 || dy != 0)) ui_on_drag(ui_);  // any use of the scene dismisses the first-start hint
      if (!ui && trusted && input_.scroll != 0) ui_on_drag(ui_);
      if (left_down_ && s_.mode == Mode::Orbit && !s_.riding()) {
        s_.drag_pixels(dx, dy, int(sc_->extent.width), int(sc_->extent.height));  // grab the planet
      } else if (left_down_ || right_down_) {  // look around (always when riding along with a satellite)
        s_.cam.yaw = std::remainder(s_.cam.yaw + dx * look_k, 2 * M_PI);
        s_.cam.pitch = std::clamp(s_.cam.pitch + dy * look_k, -1.5, 1.5);
      }
      if (!ui && trusted && input_.scroll != 0) s_.wheel(input_.scroll);
      input_.scroll = 0;
      {  // every shortcut goes through ui_keys: edges are tracked each frame, nothing fires while a text field or a popup has the keyboard
        auto key = [&](int k) { return glfwGetKey(win_, k) == GLFW_PRESS; };
        UiKeys uk;
        uk.esc = key(GLFW_KEY_ESCAPE); uk.tab = key(GLFW_KEY_TAB); uk.h = key(GLFW_KEY_H); uk.enter = key(GLFW_KEY_ENTER) || key(GLFW_KEY_KP_ENTER);
        uk.f = key(GLFW_KEY_F); uk.space = key(GLFW_KEY_SPACE); uk.k1 = key(GLFW_KEY_1); uk.k2 = key(GLFW_KEY_2); uk.k3 = key(GLFW_KEY_3);
        uk.left = key(GLFW_KEY_LEFT); uk.right = key(GLFW_KEY_RIGHT);
        if (ui_keys(ui_, s_, uk, ImGui::GetIO().WantTextInput, double(sc_->extent.width) / std::max(1u, sc_->extent.height))) break;
      }
      s_.set_aspect(double(sc_->extent.width) / std::max(1u, sc_->extent.height));

      sync_surface();
      poll_tle_refresh();
      if (o_.textures) apply_context_textures(*r_, s_, int(sc_->extent.height), 1);  // one more body map per frame while some visible body has none
      const bool cloud_updated = poll_cloud_refresh();
      sync_earth_clouds(cloud_updated);
      const bool f12 = glfwGetKey(win_, GLFW_KEY_F12) == GLFW_PRESS;
      if (f12 && !key_f12_) {  // screenshot of what is on screen (UI included) into ./shots/
        std::filesystem::create_directories("shots");
        char name[96];
        const std::time_t now = std::time(nullptr);
        std::tm tm{};
        localtime_r(&now, &tm);
        std::strftime(name, sizeof name, "shots/orbit-hop-%Y%m%d-%H%M%S.png", &tm);
        pending_shot_ = name;
      }
      key_f12_ = f12;
      ui_dt_ = frame_dt;
      s_.tick(std::min(0.1, frame_dt));
      last_tick = tnow;

      const Frame fr = draw_frame();
      if (fr == Frame::OutOfDate) { stale_ = true; continue; }
      if (fr == Frame::Skipped) continue;
      if (frames_ == 2 && !started_) {  // the bars have a size now: fit the first view into what they leave free, then open whatever --ui asked for
        started_ = true;
        if (o_.fit_view && s_.mode == Mode::Orbit) s_.go_to(views::View::Planet, double(sc_->extent.width) / std::max(1u, sc_->extent.height), true);
        apply_ui_open();
      }
      const auto now = clock::now();
      const double ms = std::chrono::duration<double, std::milli>(now - last).count();
      last = now;
      frame_ms_ = frame_ms_ == 0 ? ms : 0.95 * frame_ms_ + 0.05 * ms;
    }
    return layout_fail_ ? 1 : 0;
  }

  // Resize stress: many swapchain recreations with random sizes, a frame after each; the pass criterion is a clean validation log.
  int stress() {
    std::mt19937 rng(11);
    reset_validation_counters();
    int drawn = 0;
    for (int i = 0; i < o_.stress_resizes; ++i) {
      const uint32_t w = 16 + rng() % 1900, h = 16 + rng() % 1000;
      glfwSetWindowSize(win_, int(w), int(h));  // a tiling compositor may ignore this; the swapchain extent below is what is tested
      glfwPollEvents();
      if (o_.hdr10) sc_->want_hdr = (i / 10) % 2 == 0;  // with --hdr10: switch between HDR10 and SDR every ten recreations
      recreate(w, h);
      for (int k = 0; k < 2; ++k) {
        const Frame fr = draw_frame();
        if (fr == Frame::Drawn) ++drawn;
        else if (fr == Frame::OutOfDate) recreate(w, h);
      }
    }
    vkDeviceWaitIdle(ctx_->device);
    const bool ok = validation_errors() == 0 && validation_warnings() == 0 && recreations_ >= o_.stress_resizes;
    std::printf("%s resize stress: %d swapchain recreations (%d in HDR10), %d frames drawn, final %ux%u, %d validation errors, %d warnings\n", ok ? "PASS" : "FAIL", recreations_, hdr_recreations_, drawn,
                sc_->extent.width, sc_->extent.height, validation_errors(), validation_warnings());
    return ok ? 0 : 1;
  }

  WindowOptions o_;
  Session s_;
  int surf_body_ = -1;
  Session::EarthQuality earth_quality_ = Session::EarthQuality::Q24K;
  bool live_clouds_uploaded_ = false;
  UiState ui_;
  OverlayCache overlay_cache_;  // the overlay of the frame on screen (its markers: a click picks from them), rebuilt only when its inputs change
  views::ClickTracker click_;
  std::string pending_shot_;
  Image ui_img_;  // HDR10 only: the UI layer
  float meta_peak_ = 0, meta_paper_ = 0;
  int hdr_recreations_ = 0;
  bool key_f12_ = false;
  bool layout_fail_ = false, started_ = false;
  double ui_dt_ = 1.0 / 60;
  bool left_down_ = false, right_down_ = false;
  orbitcam::MotionGuard guard_;
  GLFWwindow* win_ = nullptr;
  Input input_;
  std::unique_ptr<Context> ctx_;
  std::unique_ptr<Swapchain> sc_;
  std::unique_ptr<Renderer> r_;
  Image hdr_;
  std::array<Slot, Renderer::kSlots> slots_{};
  std::vector<VkSemaphore> present_;
  int slot_ = 0, frames_ = 0, recreations_ = 0;
  bool stale_ = false, imgui_ready_ = false;
  double frame_ms_ = 0;
  Timings timings_;
};

}  // namespace

int run_window(const WindowOptions& o) {
  try {
    App app(o);
    return app.run();
  } catch (const std::exception& e) {
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
  }
}

}  // namespace ohop
