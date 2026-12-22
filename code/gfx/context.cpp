#include "context.hpp"

#include <GLFW/glfw3.h>
#include <VkBootstrap.h>

#include <atomic>
#include <cstdio>

namespace ohop::gfx {

static std::atomic<int> g_errors{0}, g_warnings{0};
int validation_errors() { return g_errors; }
int validation_warnings() { return g_warnings; }
void reset_validation_counters() { g_errors = 0; g_warnings = 0; }

static VKAPI_ATTR VkBool32 VKAPI_CALL on_debug(VkDebugUtilsMessageSeverityFlagBitsEXT sev, VkDebugUtilsMessageTypeFlagsEXT,
                                               const VkDebugUtilsMessengerCallbackDataEXT* d, void*) {
  if (sev & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) {
    ++g_errors;
    std::fprintf(stderr, "[vulkan error] %s\n", d->pMessage);
  } else if (sev & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
    ++g_warnings;
    std::fprintf(stderr, "[vulkan warning] %s\n", d->pMessage);
  }
  return VK_FALSE;
}

static void must(bool ok, const char* what, const std::string& msg) {
  if (!ok) throw std::runtime_error(std::string(what) + ": " + msg);
}

Context::Context(const ContextOptions& opt) {
  VK_CHECK(volkInitialize());

  vkb::InstanceBuilder ib;
  ib.set_app_name("orbit-hop").require_api_version(1, 3, 0);
  if (opt.validate) {
    ib.enable_validation_layers().set_debug_callback(on_debug).set_debug_messenger_severity(
        VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT);
    ib.add_validation_feature_enable(VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT);
  }
  if (opt.window) {
    uint32_t n = 0;
    const char** ext = glfwGetRequiredInstanceExtensions(&n);
    must(ext != nullptr, "glfw", "no Vulkan surface extensions (is Vulkan available to GLFW?)");
    for (uint32_t i = 0; i < n; ++i) ib.enable_extension(ext[i]);
    // HDR10 swapchains: only offered by the surface when this instance extension is on (SDR is unchanged by it)
    if (auto si = vkb::SystemInfo::get_system_info(); si && si->is_extension_available(VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME)) {
      ib.enable_extension(VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME);
      swapchain_colorspace = true;
    }
  }
  auto inst = ib.build();
  must(bool(inst), "instance", inst ? "" : inst.error().message());
  instance = inst->instance;
  messenger = inst->debug_messenger;
  validating = opt.validate;
  volkLoadInstance(instance);

  if (opt.window) VK_CHECK(glfwCreateWindowSurface(instance, opt.window, nullptr, &surface));

  VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
  f13.dynamicRendering = VK_TRUE;
  f13.synchronization2 = VK_TRUE;
  vkb::PhysicalDeviceSelector sel(*inst);
  if (surface) sel.set_surface(surface);
  else sel.defer_surface_initialization();
  sel.set_minimum_version(1, 3).set_required_features_13(f13).prefer_gpu_device_type(vkb::PreferredDeviceType::discrete);
  {
    VkPhysicalDeviceFeatures req{};
    req.samplerAnisotropy = VK_TRUE;
    sel.set_required_features(req);
  }
  auto pd = sel.select();
  if (!pd) {
    vkb::PhysicalDeviceSelector sel2(*inst);
    if (surface) sel2.set_surface(surface);
    else sel2.defer_surface_initialization();
    sel2.set_minimum_version(1, 3).set_required_features_13(f13).prefer_gpu_device_type(vkb::PreferredDeviceType::discrete);
    pd = sel2.select();
  } else {
    max_anisotropy = std::min(8.0f, pd->properties.limits.maxSamplerAnisotropy);
  }
  must(bool(pd), "physical device", pd ? "" : pd.error().message());
  phys = pd->physical_device;
  props = pd->properties;
  if (surface) hdr_metadata = pd->enable_extension_if_present(VK_EXT_HDR_METADATA_EXTENSION_NAME);

  vkb::DeviceBuilder db(*pd);
  auto dev = db.build();
  must(bool(dev), "device", dev ? "" : dev.error().message());
  device = dev->device;
  volkLoadDevice(device);
  auto q = dev->get_queue(vkb::QueueType::graphics);
  auto qi = dev->get_queue_index(vkb::QueueType::graphics);
  must(bool(q) && bool(qi), "queue", "no graphics queue");
  queue = *q;
  qfam = *qi;

  VmaVulkanFunctions fn{};
  fn.vkGetInstanceProcAddr = vkGetInstanceProcAddr;
  fn.vkGetDeviceProcAddr = vkGetDeviceProcAddr;
  VmaAllocatorCreateInfo ai{};
  ai.physicalDevice = phys;
  ai.device = device;
  ai.instance = instance;
  ai.vulkanApiVersion = VK_API_VERSION_1_3;
  ai.pVulkanFunctions = &fn;
  VK_CHECK(vmaCreateAllocator(&ai, &vma));

  VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  pi.queueFamilyIndex = qfam;
  VK_CHECK(vkCreateCommandPool(device, &pi, nullptr, &pool));
}

Context::~Context() {
  if (device) vkDeviceWaitIdle(device);
  if (pool) vkDestroyCommandPool(device, pool, nullptr);
  if (vma) vmaDestroyAllocator(vma);
  if (device) vkDestroyDevice(device, nullptr);
  if (surface) vkDestroySurfaceKHR(instance, surface, nullptr);
  if (messenger) vkb::destroy_debug_utils_messenger(instance, messenger);
  if (instance) vkDestroyInstance(instance, nullptr);
}

VkCommandBuffer Context::begin_now() {
  VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  ai.commandPool = pool;
  ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  ai.commandBufferCount = 1;
  VkCommandBuffer cmd;
  VK_CHECK(vkAllocateCommandBuffers(device, &ai, &cmd));
  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  VK_CHECK(vkBeginCommandBuffer(cmd, &bi));
  return cmd;
}

void Context::end_now(VkCommandBuffer cmd) {
  VK_CHECK(vkEndCommandBuffer(cmd));
  VkCommandBufferSubmitInfo ci{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
  ci.commandBuffer = cmd;
  VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
  si.commandBufferInfoCount = 1;
  si.pCommandBufferInfos = &ci;
  VK_CHECK(vkQueueSubmit2(queue, 1, &si, VK_NULL_HANDLE));
  VK_CHECK(vkQueueWaitIdle(queue));
  vkFreeCommandBuffers(device, pool, 1, &cmd);
}

}  // namespace ohop::gfx
