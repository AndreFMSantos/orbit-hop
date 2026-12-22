cmake_minimum_required(VERSION 3.20)
project(orbit_hop LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)  # old deps (doctest) declare cmake_minimum_required < 3.5, removed in CMake 4

include(FetchContent)
FetchContent_Declare(doctest GIT_REPOSITORY https://github.com/doctest/doctest.git GIT_TAG v2.4.11)
# tinyexr (header only + tinyexr.cc + miniz): non-existent SOURCE_SUBDIR = download only, do not run their CMakeLists
FetchContent_Declare(tinyexr GIT_REPOSITORY https://github.com/syoyo/tinyexr.git GIT_TAG v1.0.8 SOURCE_SUBDIR ohop-no-cmake)
# stb_image (public domain): decoder for the surface textures; pinned commit, download only
FetchContent_Declare(stb GIT_REPOSITORY https://github.com/nothings/stb.git GIT_TAG 6b5799bae8a1fe3792691ef4b72ae26434c3e799 SOURCE_SUBDIR ohop-no-cmake)
FetchContent_MakeAvailable(doctest tinyexr stb)

# --- Vulkan stack, all pinned to 1.4.363 ---
# The headers come with the rest (v3 block 7): distributions ship older ones (Ubuntu 24.04: 1.3.275, which vk-bootstrap 1.4 does not build
# against). Only the loader (libvulkan) comes from the system, at run time through volk; no Vulkan SDK or headers package is needed to build.
FetchContent_Declare(vulkan_headers GIT_REPOSITORY https://github.com/KhronosGroup/Vulkan-Headers.git GIT_TAG v1.4.363)
FetchContent_MakeAvailable(vulkan_headers)  # Vulkan::Headers, used by vk-bootstrap as it is
set(VULKAN_HEADERS_INSTALL_DIR ${vulkan_headers_SOURCE_DIR})  # volk: these headers, not the system's
find_program(GLSLC glslc HINTS $ENV{VULKAN_SDK}/bin REQUIRED)
FetchContent_Declare(volk GIT_REPOSITORY https://github.com/zeux/volk.git GIT_TAG vulkan-sdk-1.4.363.0)
FetchContent_Declare(vk_bootstrap GIT_REPOSITORY https://github.com/charles-lunarg/vk-bootstrap.git GIT_TAG v1.4.363)
FetchContent_Declare(vma GIT_REPOSITORY https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator.git GIT_TAG v3.5.0)
FetchContent_Declare(glfw GIT_REPOSITORY https://github.com/glfw/glfw.git GIT_TAG 3.4)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_Declare(imgui GIT_REPOSITORY https://github.com/ocornut/imgui.git GIT_TAG v1.93.0)
FetchContent_MakeAvailable(volk vk_bootstrap vma glfw imgui)

enable_testing()
add_subdirectory(core)
add_subdirectory(gfx)
add_subdirectory(app)
add_subdirectory(shaders)

add_custom_target(fetch_data
  COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/tools/fetch_data.sh"
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
  COMMENT "Fetching sky map, surface textures, and baking JPL Horizons ephemeris"
)
