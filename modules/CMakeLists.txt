# glad, the OpenGL loader, is kept as generated code (README.md, "Adding it to a project"). vkm_opengl/core/gl.h includes its header.
message("[VKM_OPENGL] Modules:")
message("\t- glad | Path: ${CMAKE_CURRENT_SOURCE_DIR}/glad (https://github.com/Dav1dde/glad)")

add_library(vkm_opengl_glad OBJECT ${CMAKE_CURRENT_SOURCE_DIR}/glad/src/gl.c)
set_target_properties(vkm_opengl_glad PROPERTIES POSITION_INDEPENDENT_CODE ON)
# SYSTEM keeps the warnings of glad's header away from the library and its consumers.
target_include_directories(vkm_opengl_glad SYSTEM PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/glad/include>
    $<INSTALL_INTERFACE:include>
)
