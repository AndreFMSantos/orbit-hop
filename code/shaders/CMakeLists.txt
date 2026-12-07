set(SHADER_SOURCES fullscreen.vert scene.frag tonemap.frag)
set(SPV)
foreach(s ${SHADER_SOURCES})
  add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/shaders/${s}.spv
    COMMAND ${GLSLC} --target-env=vulkan1.3 -O ${CMAKE_CURRENT_SOURCE_DIR}/${s} -o ${CMAKE_BINARY_DIR}/shaders/${s}.spv
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${s} COMMENT "glslc ${s}")
  list(APPEND SPV ${CMAKE_BINARY_DIR}/shaders/${s}.spv)
endforeach()
add_custom_target(shaders ALL DEPENDS ${SPV})
