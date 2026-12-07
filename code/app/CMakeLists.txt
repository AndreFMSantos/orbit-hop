# Dear ImGui (no CMake of its own): core + GLFW and Vulkan backends, Vulkan functions through volk
set(IMGUI_DIR ${imgui_SOURCE_DIR})
add_library(ohop_imgui STATIC ${IMGUI_DIR}/imgui.cpp ${IMGUI_DIR}/imgui_draw.cpp ${IMGUI_DIR}/imgui_tables.cpp ${IMGUI_DIR}/imgui_widgets.cpp
  ${IMGUI_DIR}/backends/imgui_impl_glfw.cpp ${IMGUI_DIR}/backends/imgui_impl_vulkan.cpp)
target_include_directories(ohop_imgui PUBLIC ${IMGUI_DIR} ${IMGUI_DIR}/backends)
target_compile_definitions(ohop_imgui PUBLIC IMGUI_IMPL_VULKAN_USE_VOLK)
target_link_libraries(ohop_imgui PUBLIC glfw volk::volk_headers)
target_compile_options(ohop_imgui PRIVATE -w)  # third-party code

# the UI font (Noto Sans, SIL OFL, see fonts/) is embedded in the binary
function(embed_font name file)
  set(out ${CMAKE_CURRENT_BINARY_DIR}/font_${name}.cpp)
  add_custom_command(OUTPUT ${out} COMMAND ${CMAKE_COMMAND} -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/fonts/${file} -DOUTPUT=${out} -DSYMBOL=ohop_font_${name} -P ${CMAKE_CURRENT_SOURCE_DIR}/fonts/embed.cmake
    DEPENDS fonts/${file} fonts/embed.cmake)
  set(FONT_SOURCES ${FONT_SOURCES} ${out} PARENT_SCOPE)
endfunction()
embed_font(regular NotoSans-Regular-subset.ttf)

embed_font(medium NotoSans-Medium-subset.ttf)

add_executable(orbit-hop main.cpp selftest.cpp window_app.cpp ui.cpp ${FONT_SOURCES})
target_link_libraries(orbit-hop PRIVATE ohop_gfx ohop_imgui ohop_exr ohop_img)
target_compile_options(orbit-hop PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
target_compile_definitions(orbit-hop PRIVATE OHOP_SHADER_DIR="${CMAKE_BINARY_DIR}/shaders" OHOP_DATA_DEFAULT="${CMAKE_SOURCE_DIR}/../data"
  OHOP_GLSLC="${GLSLC}" OHOP_SHADER_SRC_DIR="${CMAKE_SOURCE_DIR}/shaders")
add_dependencies(orbit-hop shaders)
add_test(NAME gpu_selftest COMMAND orbit-hop --selftest)
# opens a real window for a few seconds: run on demand (ctest -C window), not in the default run
add_test(NAME window_resize_stress COMMAND orbit-hop --selftest-window 100 CONFIGURATIONS window)
