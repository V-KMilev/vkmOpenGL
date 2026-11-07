# glad, the OpenGL loader, kept in the repository so nothing is fetched (README.md, "Use"). Its objects are the library's own; its header is the consumer's too, as vkm_opengl/core/gl.h includes it.
message("[VKM_OPENGL] Modules:")
message("\t- glad | Path: ${CMAKE_CURRENT_SOURCE_DIR}/glad (https://github.com/Dav1dde/glad)")

add_library(vkm_opengl_glad OBJECT ${CMAKE_CURRENT_SOURCE_DIR}/glad/src/gl.c)
set_target_properties(vkm_opengl_glad PROPERTIES POSITION_INDEPENDENT_CODE ON)
# SYSTEM: its header reaches this library and its consumers as a system header, so their warnings stay their own.
target_include_directories(vkm_opengl_glad SYSTEM PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/glad/include>
    $<INSTALL_INTERFACE:include>
)
