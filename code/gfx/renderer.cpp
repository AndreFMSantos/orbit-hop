#include "ohop/blackbody_colour.hpp"
#include "ohop/bodies.hpp"
#include "ohop/half.hpp"
#include "renderer.hpp"

#include <cstdio>
#include <future>
#include <stdexcept>
#include <cstring>
#include <fstream>
#include <vector>

namespace ohop::gfx {

VkShaderModule Renderer::load_module(const std::string& name) const {
  const std::string path = dir_ + "/" + name + ".spv";
  std::ifstream f(path, std::ios::binary | std::ios::ate);
  if (!f) throw std::runtime_error("cannot open shader " + path + " (build the 'shaders' target)");
  std::vector<char> code(size_t(f.tellg()));
  f.seekg(0);
  f.read(code.data(), std::streamsize(code.size()));
  VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
  ci.codeSize = code.size();
  ci.pCode = reinterpret_cast<const uint32_t*>(code.data());
  VkShaderModule m;
  VK_CHECK(vkCreateShaderModule(c_.device, &ci, nullptr, &m));
  return m;
}

VkPipeline Renderer::make_pipeline(VkShaderModule vert, VkShaderModule frag, VkPipelineLayout layout, VkFormat color_format) {
  VkPipelineShaderStageCreateInfo st[2]{{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}, {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
  st[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
  st[0].module = vert;
  st[0].pName = "main";
  st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
  st[1].module = frag;
  st[1].pName = "main";
  VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  vp.viewportCount = vp.scissorCount = 1;
  VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  rs.polygonMode = VK_POLYGON_MODE_FILL;
  rs.cullMode = VK_CULL_MODE_NONE;
  rs.lineWidth = 1.0f;
  VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
  VkPipelineColorBlendAttachmentState cba{};
  cba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
  VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  cb.attachmentCount = 1;
  cb.pAttachments = &cba;
  const VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
  VkPipelineDynamicStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
  ds.dynamicStateCount = 2;
  ds.pDynamicStates = dyn;
  VkPipelineRenderingCreateInfo ri{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
  ri.colorAttachmentCount = 1;
  ri.pColorAttachmentFormats = &color_format;
  VkGraphicsPipelineCreateInfo gi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
  gi.pNext = &ri;
  gi.stageCount = 2;
  gi.pStages = st;
  gi.pVertexInputState = &vi;
  gi.pInputAssemblyState = &ia;
  gi.pViewportState = &vp;
  gi.pRasterizationState = &rs;
  gi.pMultisampleState = &ms;
  gi.pColorBlendState = &cb;
  gi.pDynamicState = &ds;
  gi.layout = layout;
  VkPipeline p;
  VK_CHECK(vkCreateGraphicsPipelines(c_.device, VK_NULL_HANDLE, 1, &gi, nullptr, &p));
  return p;
}

Renderer::Renderer(Context& c, std::string shader_dir) : c_(c), dir_(std::move(shader_dir)) {
  vert_ = load_module("fullscreen.vert");
  scene_frag_ = load_module("scene.frag");
  tone_frag_ = load_module("tonemap.frag");

  auto dsl = [&](std::initializer_list<VkDescriptorType> types) {
    std::vector<VkDescriptorSetLayoutBinding> b;
    uint32_t i = 0;
    for (VkDescriptorType t : types) b.push_back({i++, t, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr});
    VkDescriptorSetLayoutCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    ci.bindingCount = uint32_t(b.size());
    ci.pBindings = b.data();
    VkDescriptorSetLayout l;
    VK_CHECK(vkCreateDescriptorSetLayout(c_.device, &ci, nullptr, &l));
    return l;
  };
  scene_dsl_ = dsl({VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                    VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                    VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,  // 9, 10: atmosphere LUTs
                    VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER});  // 11: the spacecraft models
  tone_dsl_ = dsl({VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER});  // the HDR image, the UI image (HDR window)

  VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  pl.setLayoutCount = 1;
  pl.pSetLayouts = &scene_dsl_;
  VK_CHECK(vkCreatePipelineLayout(c_.device, &pl, nullptr, &scene_pl_));
  const VkPushConstantRange pc{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(PostParams)};
  pl.pSetLayouts = &tone_dsl_;
  pl.pushConstantRangeCount = 1;
  pl.pPushConstantRanges = &pc;
  VK_CHECK(vkCreatePipelineLayout(c_.device, &pl, nullptr, &tone_pl_));

  scene_pipe_ = make_pipeline(vert_, scene_frag_, scene_pl_, kHdrFormat);
  tone_pipe_ = make_pipeline(vert_, tone_frag_, tone_pl_, kLdrFormat);
  tone_pipe16_ = make_pipeline(vert_, tone_frag_, tone_pl_, kHdr10Format);
  tone_pipe10_ = make_pipeline(vert_, tone_frag_, tone_pl_, kHdr10WindowFormat);

  VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  si.magFilter = si.minFilter = VK_FILTER_LINEAR;          // the tone-map reads texel (texelFetch) for the image and filtered mips for the bloom
  si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
  si.maxLod = VK_LOD_CLAMP_NONE;
  si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  VK_CHECK(vkCreateSampler(c_.device, &si, nullptr, &sampler_));

  const VkDescriptorPoolSize sizes[2] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2 * kSlots}, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 13 * kSlots}};
  VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  dp.maxSets = 2 * kSlots;
  dp.poolSizeCount = 2;
  dp.pPoolSizes = sizes;
  VK_CHECK(vkCreateDescriptorPool(c_.device, &dp, nullptr, &pool_));

  for (int i = 0; i < kSlots; ++i) {
    ubo_[i] = create_buffer(c_, kSceneBlockBytes, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, BufferKind::Upload);
    craft_ubo_[i] = create_buffer(c_, sizeof(CraftBlock), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, BufferKind::Upload);
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = pool_;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &scene_dsl_;
    VK_CHECK(vkAllocateDescriptorSets(c_.device, &ai, &scene_set_[i]));
    ai.pSetLayouts = &tone_dsl_;
    VK_CHECK(vkAllocateDescriptorSets(c_.device, &ai, &tone_set_[i]));
    const VkDescriptorBufferInfo bi{ubo_[i].buffer, 0, kSceneBlockBytes}, bc{craft_ubo_[i].buffer, 0, sizeof(CraftBlock)};
    VkWriteDescriptorSet w[2]{{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}, {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}};
    for (int k = 0; k < 2; ++k) {
      w[k].dstSet = scene_set_[i];
      w[k].dstBinding = k == 0 ? 0 : 11;
      w[k].descriptorCount = 1;
      w[k].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
      w[k].pBufferInfo = k == 0 ? &bi : &bc;
    }
    vkUpdateDescriptorSets(c_.device, 2, w, 0, nullptr);
  }

  VkSamplerCreateInfo ski{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  ski.magFilter = ski.minFilter = VK_FILTER_LINEAR;
  ski.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
  ski.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;           // right ascension wraps
  ski.addressModeV = ski.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;  // declination does not
  ski.maxLod = VK_LOD_CLAMP_NONE;
  if (c_.max_anisotropy > 1.0f) {
    ski.anisotropyEnable = VK_TRUE;
    ski.maxAnisotropy = c_.max_anisotropy;
  }
  VK_CHECK(vkCreateSampler(c_.device, &ski, nullptr, &sky_sampler_));
  sky::Skymap black;
  black.w = black.h = 1;
  black.rgb.assign(3, 0);
  sky_ = create_sky_texture(c_, black);
  sky_.texel_angle = 0;  // the placeholder means "no sky"
  bind_view(1, sky_.image.view, sky_sampler_);
  surf_ = create_sky_texture(c_, black);
  surf_.texel_angle = 0;
  bind_view(2, surf_.image.view, sky_sampler_);
  clouds_ = create_sky_texture(c_, black);
  clouds_.texel_angle = 0;
  bind_view(4, clouds_.image.view, sky_sampler_);
  night_ = create_sky_texture(c_, black);
  night_.texel_angle = 0;
  bind_view(5, night_.image.view, sky_sampler_);
  bodies_ = create_srgb_array(c_, kBodyTexWidth, kBodyTexHeight, kBodyTexLayers);
  bind_view(6, bodies_.view, sky_sampler_);
  {
    VkSamplerCreateInfo ti{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    ti.magFilter = ti.minFilter = VK_FILTER_LINEAR;
    ti.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    ti.addressModeU = ti.addressModeV = ti.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    ti.maxLod = VK_LOD_CLAMP_NONE;
    if (c_.max_anisotropy > 1.0f) {
      ti.anisotropyEnable = VK_TRUE;
      ti.maxAnisotropy = c_.max_anisotropy;
    }
    VK_CHECK(vkCreateSampler(c_.device, &ti, nullptr, &tile_sampler_));
    surf_tiles_stub_ = create_srgb_array(c_, 1, 1, 1);
    bind_view(7, surf_tiles_stub_.view, tile_sampler_);
    bind_view(8, surf_tiles_stub_.view, tile_sampler_);
  }

  // Doppler colour table (core/include/ohop/blackbody_colour.hpp): 257 x 65 RGBA16F, linear filtering, clamped
  {
    const std::vector<float> tab = bb::make_doppler_table();
    const uint32_t w = bb::kNumD, h = bb::kNumT + 1;
    dop_ = create_image(c_, {w, h}, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    Buffer stage = create_buffer(c_, VkDeviceSize(w) * h * 8, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, BufferKind::Upload);
    uint16_t* dst = static_cast<uint16_t*>(stage.mapped);
    for (size_t i = 0; i < size_t(w) * h * 4; ++i) dst[i] = float_to_half(tab[i]);
    vmaFlushAllocation(c_.vma, stage.alloc, 0, VK_WHOLE_SIZE);
    c_.submit_now([&](VkCommandBuffer cmd) {
      transition(cmd, dop_.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
      const VkBufferImageCopy region{0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {w, h, 1}};
      vkCmdCopyBufferToImage(cmd, stage.buffer, dop_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
      transition(cmd, dop_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    });
    destroy_buffer(c_, stage);
    VkSamplerCreateInfo di{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    di.magFilter = di.minFilter = VK_FILTER_LINEAR;
    di.addressModeU = di.addressModeV = di.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    VK_CHECK(vkCreateSampler(c_.device, &di, nullptr, &dop_sampler_));
    bind_view(3, dop_.view, dop_sampler_);
  }

  // atmosphere LUTs (core/include/ohop/atmosphere.hpp, Hillaire 2020): one layer per body with an atmosphere, built on the CPU in parallel (~0.1 s)
  {
    const int n = int(atmosphere::kLutBodies.size());
    atm_trans_ = create_sky_array(c_, atmosphere::kTransW, atmosphere::kTransH, uint32_t(n));
    atm_ms_ = create_sky_array(c_, atmosphere::kMsN, atmosphere::kMsN, uint32_t(n));
    std::vector<std::future<atmosphere::Luts>> jobs;
    for (const std::string_view name : atmosphere::kLutBodies)
      jobs.push_back(std::async(std::launch::async, [name] { return atmosphere::make_luts(atmosphere::for_body(name), bodies::catalogue()[size_t(bodies::find(name))].radius); }));
    for (int i = 0; i < n; ++i) upload_atmosphere(i, jobs[size_t(i)].get());
    bind_view(9, atm_trans_.view, dop_sampler_);  // linear, clamped, level 0
    bind_view(10, atm_ms_.view, dop_sampler_);
  }

  // one transparent texel for the tone-map's UI binding when there is no UI image (SDR, video, headless)
  {
    ui_stub_ = create_image(c_, {1, 1}, kLdrFormat, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    c_.submit_now([&](VkCommandBuffer cmd) {
      transition(cmd, ui_stub_.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
      const VkClearColorValue zero{};
      const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
      vkCmdClearColorImage(cmd, ui_stub_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &all);
      transition(cmd, ui_stub_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    });
    bind_ui(VK_NULL_HANDLE);
  }

  VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
  qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
  qi.queryCount = 3 * kSlots;
  VK_CHECK(vkCreateQueryPool(c_.device, &qi, nullptr, &queries_));
}

void Renderer::bind_view(uint32_t binding, VkImageView v, VkSampler s) {
  for (int i = 0; i < kSlots; ++i) {
    const VkDescriptorImageInfo ii{s, v, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstSet = scene_set_[i];
    w.dstBinding = binding;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    w.pImageInfo = &ii;
    vkUpdateDescriptorSets(c_.device, 1, &w, 0, nullptr);
  }
}

bool Renderer::reload_shaders() {
  VkShaderModule v = VK_NULL_HANDLE, sf = VK_NULL_HANDLE, tf = VK_NULL_HANDLE;
  VkPipeline sp = VK_NULL_HANDLE, tp = VK_NULL_HANDLE, tp16 = VK_NULL_HANDLE, tp10 = VK_NULL_HANDLE;
  try {
    vkDeviceWaitIdle(c_.device);
    v = load_module("fullscreen.vert");
    sf = load_module("scene.frag");
    tf = load_module("tonemap.frag");
    sp = make_pipeline(v, sf, scene_pl_, kHdrFormat);
    tp = make_pipeline(v, tf, tone_pl_, kLdrFormat);
    tp16 = make_pipeline(v, tf, tone_pl_, kHdr10Format);
    tp10 = make_pipeline(v, tf, tone_pl_, kHdr10WindowFormat);
  } catch (const std::exception& e) {
    std::fprintf(stderr, "shader reload failed: %s\n", e.what());
    if (sp) vkDestroyPipeline(c_.device, sp, nullptr);
    if (tp) vkDestroyPipeline(c_.device, tp, nullptr);
    if (tp16) vkDestroyPipeline(c_.device, tp16, nullptr);
    if (tp10) vkDestroyPipeline(c_.device, tp10, nullptr);
    for (VkShaderModule m : {v, sf, tf}) if (m) vkDestroyShaderModule(c_.device, m, nullptr);
    return false;
  }
  vkDestroyPipeline(c_.device, scene_pipe_, nullptr);
  vkDestroyPipeline(c_.device, tone_pipe_, nullptr);
  vkDestroyPipeline(c_.device, tone_pipe16_, nullptr);
  vkDestroyPipeline(c_.device, tone_pipe10_, nullptr);
  vkDestroyShaderModule(c_.device, vert_, nullptr);
  vkDestroyShaderModule(c_.device, scene_frag_, nullptr);
  vkDestroyShaderModule(c_.device, tone_frag_, nullptr);
  vert_ = v; scene_frag_ = sf; tone_frag_ = tf; scene_pipe_ = sp; tone_pipe_ = tp; tone_pipe16_ = tp16; tone_pipe10_ = tp10;
  return true;
}

void Renderer::set_sky(const sky::Skymap& map) {
  vkDeviceWaitIdle(c_.device);
  SkyTexture t = create_sky_texture(c_, map);
  bind_view(1, t.image.view, sky_sampler_);
  destroy_sky_texture(c_, sky_);
  sky_ = t;
}

void Renderer::set_surface(const sky::Skymap* map) {
  vkDeviceWaitIdle(c_.device);
  surf_tiles_texel_angle_ = 0;
  sky::Skymap none;
  none.w = none.h = 1;
  none.rgb.assign(3, 0);
  SkyTexture t = create_sky_texture(c_, map ? *map : none);
  if (!map) t.texel_angle = 0;
  bind_view(2, t.image.view, sky_sampler_);
  destroy_sky_texture(c_, surf_);
  surf_ = t;
}

void Renderer::set_surface_srgb(const surface::SrgbMap* map) {
  vkDeviceWaitIdle(c_.device);
  surf_tiles_texel_angle_ = 0;
  surface::SrgbMap none;
  none.w = none.h = 1;
  none.rgba = {0, 0, 0, 255};
  SkyTexture t = create_srgb_texture(c_, map ? *map : none);
  if (!map) t.texel_angle = 0;
  bind_view(2, t.image.view, sky_sampler_);
  destroy_sky_texture(c_, surf_);
  surf_ = t;
}

void Renderer::set_surface_tiles(const surface::LoadedSrgbTiles* tiles) {
  vkDeviceWaitIdle(c_.device);
  if (!tiles || tiles->tiles.empty()) {
    surf_tiles_texel_angle_ = 0;
    if (surf_tiles_.view) {
      bind_view(7, surf_tiles_stub_.view, tile_sampler_);
      destroy_sky_array(c_, surf_tiles_);
    }
    return;
  }
  const uint32_t layers = uint32_t(tiles->cols * tiles->rows);
  if (surf_tiles_.w != uint32_t(tiles->tile_w) || surf_tiles_.h != uint32_t(tiles->tile_h) || surf_tiles_.layers != layers) {
    bind_view(7, surf_tiles_stub_.view, tile_sampler_);
    destroy_sky_array(c_, surf_tiles_);
    surf_tiles_ = create_srgb_array(c_, uint32_t(tiles->tile_w), uint32_t(tiles->tile_h), layers);
  }
  for (uint32_t i = 0; i < layers; ++i) {
    fill_srgb_layer(c_, surf_tiles_, i, tiles->tiles[i]);
  }
  bind_view(7, surf_tiles_.view, tile_sampler_);
  surf_tiles_texel_angle_ = 2.0 * M_PI / double(tiles->full_w);
}

void Renderer::set_night_tiles(const surface::LoadedSrgbTiles* tiles) {
  vkDeviceWaitIdle(c_.device);
  if (!tiles || tiles->tiles.empty()) {
    if (night_tiles_.view) {
      bind_view(8, surf_tiles_stub_.view, tile_sampler_);
      destroy_sky_array(c_, night_tiles_);
    }
    return;
  }
  const uint32_t layers = uint32_t(tiles->cols * tiles->rows);
  if (night_tiles_.w != uint32_t(tiles->tile_w) || night_tiles_.h != uint32_t(tiles->tile_h) || night_tiles_.layers != layers) {
    bind_view(8, surf_tiles_stub_.view, tile_sampler_);
    destroy_sky_array(c_, night_tiles_);
    night_tiles_ = create_srgb_array(c_, uint32_t(tiles->tile_w), uint32_t(tiles->tile_h), layers);
  }
  for (uint32_t i = 0; i < layers; ++i) {
    fill_srgb_layer(c_, night_tiles_, i, tiles->tiles[i]);
  }
  bind_view(8, night_tiles_.view, tile_sampler_);
}

void Renderer::set_extra(int which, const sky::Skymap* map) {
  vkDeviceWaitIdle(c_.device);
  sky::Skymap none;
  none.w = none.h = 1;
  none.rgb.assign(3, 0);
  SkyTexture t = create_sky_texture(c_, map ? *map : none);
  if (!map) t.texel_angle = 0;
  SkyTexture& slot = which == 0 ? clouds_ : night_;
  bind_view(which == 0 ? 4u : 5u, t.image.view, sky_sampler_);
  destroy_sky_texture(c_, slot);
  slot = t;
}

void Renderer::set_extra_srgb(int which, const surface::SrgbMap* map) {
  vkDeviceWaitIdle(c_.device);
  surface::SrgbMap none;
  none.w = none.h = 1;
  none.rgba = {0, 0, 0, 255};
  SkyTexture t = create_srgb_texture(c_, map ? *map : none);
  if (!map) t.texel_angle = 0;
  SkyTexture& slot = which == 0 ? clouds_ : night_;
  bind_view(which == 0 ? 4u : 5u, t.image.view, sky_sampler_);
  destroy_sky_texture(c_, slot);
  slot = t;
}

void Renderer::upload_atmosphere(int layer, const atmosphere::Luts& l) {
  auto put = [&](SkyArray& a, const std::vector<float>& src, int w, int h) {
    sky::Skymap m;
    m.w = w; m.h = h;
    m.rgb.resize(size_t(w) * h * 3);
    for (size_t i = 0; i < size_t(w) * h; ++i)
      for (int c = 0; c < 3; ++c) m.rgb[3 * i + size_t(c)] = float_to_half(src[4 * i + size_t(c)]);
    if (!fill_sky_layer(c_, a, uint32_t(layer), m)) throw std::runtime_error("atmosphere LUT: wrong size");
  };
  put(atm_trans_, l.trans, atmosphere::kTransW, atmosphere::kTransH);
  put(atm_ms_, l.ms, atmosphere::kMsN, atmosphere::kMsN);
}

void Renderer::set_atmosphere(int layer, const atmosphere::Params& p, double radius) {
  vkDeviceWaitIdle(c_.device);
  upload_atmosphere(layer, atmosphere::make_luts(p, radius));
}

bool Renderer::set_body_texture(int layer, const sky::Skymap& map) {
  if (layer < 0) return false;
  vkDeviceWaitIdle(c_.device);
  return fill_sky_layer(c_, bodies_, uint32_t(layer), map);
}

bool Renderer::set_body_texture_srgb(int layer, const surface::SrgbMap& map) {
  if (layer < 0) return false;
  vkDeviceWaitIdle(c_.device);
  return fill_srgb_layer(c_, bodies_, uint32_t(layer), map);
}

Renderer::~Renderer() {
  vkDeviceWaitIdle(c_.device);
  destroy_sky_array(c_, bodies_);
  destroy_sky_array(c_, surf_tiles_);
  destroy_sky_array(c_, night_tiles_);
  destroy_sky_array(c_, surf_tiles_stub_);
  destroy_sky_array(c_, atm_trans_);
  destroy_sky_array(c_, atm_ms_);
  destroy_sky_texture(c_, sky_);
  destroy_sky_texture(c_, surf_);
  destroy_sky_texture(c_, clouds_);
  destroy_sky_texture(c_, night_);
  destroy_image(c_, dop_);
  destroy_image(c_, ui_stub_);
  vkDestroySampler(c_.device, dop_sampler_, nullptr);
  vkDestroySampler(c_.device, tile_sampler_, nullptr);
  vkDestroySampler(c_.device, sky_sampler_, nullptr);
  vkDestroyQueryPool(c_.device, queries_, nullptr);
  for (auto& b : ubo_) destroy_buffer(c_, b);
  for (auto& b : craft_ubo_) destroy_buffer(c_, b);
  vkDestroyDescriptorPool(c_.device, pool_, nullptr);
  vkDestroySampler(c_.device, sampler_, nullptr);
  vkDestroyPipeline(c_.device, scene_pipe_, nullptr);
  vkDestroyPipeline(c_.device, tone_pipe_, nullptr);
  vkDestroyPipeline(c_.device, tone_pipe16_, nullptr);
  vkDestroyPipeline(c_.device, tone_pipe10_, nullptr);
  vkDestroyPipelineLayout(c_.device, scene_pl_, nullptr);
  vkDestroyPipelineLayout(c_.device, tone_pl_, nullptr);
  vkDestroyDescriptorSetLayout(c_.device, scene_dsl_, nullptr);
  vkDestroyDescriptorSetLayout(c_.device, tone_dsl_, nullptr);
  vkDestroyShaderModule(c_.device, vert_, nullptr);
  vkDestroyShaderModule(c_.device, scene_frag_, nullptr);
  vkDestroyShaderModule(c_.device, tone_frag_, nullptr);
}

void Renderer::bind_hdr(VkImageView hdr_view) {
  for (int i = 0; i < kSlots; ++i) {
    const VkDescriptorImageInfo ii{sampler_, hdr_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstSet = tone_set_[i];
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    w.pImageInfo = &ii;
    vkUpdateDescriptorSets(c_.device, 1, &w, 0, nullptr);
  }
}

void Renderer::bind_ui(VkImageView ui_view) {
  for (int i = 0; i < kSlots; ++i) {
    const VkDescriptorImageInfo ii{sampler_, ui_view ? ui_view : ui_stub_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstSet = tone_set_[i];
    w.dstBinding = 1;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    w.pImageInfo = &ii;
    vkUpdateDescriptorSets(c_.device, 1, &w, 0, nullptr);
  }
}

static void begin_pass(VkCommandBuffer cmd, VkImageView view, VkExtent2D ext) {
  VkRenderingAttachmentInfo a{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
  a.imageView = view;
  a.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  a.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  a.clearValue.color = {{0, 0, 0, 1}};
  VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
  ri.renderArea = {{0, 0}, ext};
  ri.layerCount = 1;
  ri.colorAttachmentCount = 1;
  ri.pColorAttachments = &a;
  vkCmdBeginRendering(cmd, &ri);
  const VkViewport vp{0, 0, float(ext.width), float(ext.height), 0, 1};
  const VkRect2D sc{{0, 0}, ext};
  vkCmdSetViewport(cmd, 0, 1, &vp);
  vkCmdSetScissor(cmd, 0, 1, &sc);
}

void Renderer::record(VkCommandBuffer cmd, int slot, const SceneParams& p, const PostParams& post, const Image& hdr, VkImage ldr_image, VkImageView ldr_view, VkFormat ldr_format) {
  std::memcpy(ubo_[slot].mapped, &p, kSceneBlockBytes);
  vmaFlushAllocation(c_.vma, ubo_[slot].alloc, 0, kSceneBlockBytes);
  std::memcpy(craft_ubo_[slot].mapped, &p.craft, sizeof p.craft);
  vmaFlushAllocation(c_.vma, craft_ubo_[slot].alloc, 0, sizeof p.craft);
  const VkExtent2D ext = hdr.extent;
  const uint32_t q0 = uint32_t(3 * slot);

  vkCmdResetQueryPool(cmd, queries_, q0, 3);
  vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, queries_, q0);

  transition(cmd, hdr.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
  begin_pass(cmd, hdr.view0, ext);
  vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, scene_pipe_);
  vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, scene_pl_, 0, 1, &scene_set_[slot], 0, nullptr);
  vkCmdDraw(cmd, 3, 1, 0, 0);
  vkCmdEndRendering(cmd);
  if (hdr.mips > 1 && post.bloom > 0.0f) {
    // mip chain by successive blits (box-ish, linear): the bloom is a weighted sum of the coarse levels
    transition(cmd, hdr.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, 0, 1);
    transition(cmd, hdr.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, hdr.mips - 1);
    int32_t mw = int32_t(ext.width), mh = int32_t(ext.height);
    for (uint32_t i = 1; i < hdr.mips; ++i) {
      const int32_t nw = std::max(mw / 2, 1), nh = std::max(mh / 2, 1);
      VkImageBlit blit{};
      blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i - 1, 0, 1};
      blit.srcOffsets[1] = {mw, mh, 1};
      blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i, 0, 1};
      blit.dstOffsets[1] = {nw, nh, 1};
      vkCmdBlitImage(cmd, hdr.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, hdr.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
      transition(cmd, hdr.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, i, 1);
      mw = nw; mh = nh;
    }
    transition(cmd, hdr.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, hdr.mips);
  } else {
    transition(cmd, hdr.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, 1);
    if (hdr.mips > 1) transition(cmd, hdr.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 1, hdr.mips - 1);  // unused levels, but the view spans them
  }
  vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, queries_, q0 + 1);

  transition(cmd, ldr_image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
  begin_pass(cmd, ldr_view, ext);
  vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, ldr_format == kHdr10Format ? tone_pipe16_ : ldr_format == kHdr10WindowFormat ? tone_pipe10_ : tone_pipe_);
  vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, tone_pl_, 0, 1, &tone_set_[slot], 0, nullptr);
  vkCmdPushConstants(cmd, tone_pl_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof post, &post);
  vkCmdDraw(cmd, 3, 1, 0, 0);
  vkCmdEndRendering(cmd);
  vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, queries_, q0 + 2);
}

Timings Renderer::timings(int slot) const {
  uint64_t t[3] = {};
  const VkResult r = vkGetQueryPoolResults(c_.device, queries_, uint32_t(3 * slot), 3, sizeof t, t, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT);
  if (r != VK_SUCCESS) return {};
  const double ns = c_.props.limits.timestampPeriod;
  return {double(t[1] - t[0]) * ns * 1e-6, double(t[2] - t[1]) * ns * 1e-6};
}

}  // namespace ohop::gfx
