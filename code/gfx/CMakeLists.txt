add_library(ohop_gfx STATIC context.cpp resources.cpp renderer.cpp offscreen.cpp swapchain.cpp sky.cpp vma.cpp)
target_include_directories(ohop_gfx PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/.. )
target_link_libraries(ohop_gfx PUBLIC ohop_core Vulkan::Headers volk::volk_headers vk-bootstrap::vk-bootstrap GPUOpen::VulkanMemoryAllocator glfw)
# a Vulkan app: glfw3.h must not pull in the OpenGL headers (absent on a clean system); the Vulkan declarations come from volk.h included first
target_compile_definitions(ohop_gfx PUBLIC GLFW_INCLUDE_NONE)
target_compile_options(ohop_gfx PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
set_source_files_properties(vma.cpp PROPERTIES COMPILE_OPTIONS -w)  # third-party implementation
target_sources(ohop_gfx PRIVATE ${volk_SOURCE_DIR}/volk.c)
