cmake_minimum_required(VERSION 3.28.0)

project(vkm_opengl VERSION 1.1.1 LANGUAGES C CXX)

# clang-cl is refused too: it is Clang, but it reads -Wall as every warning there is.
if(NOT CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$" OR NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "GNU")
    message(FATAL_ERROR
        "vkm_opengl builds with GCC or Clang through a GNU-style driver, not ${CMAKE_CXX_COMPILER} "
        "(${CMAKE_CXX_COMPILER_ID}): set CMAKE_CXX_COMPILER to g++ or clang++; see README.md."
    )
endif()

message("[VKM_OPENGL] Building vkm_opengl v${PROJECT_VERSION}")

# glm's types are in the library's API, and vkm_log writes the consumer's one log, so both are the consumer's copies.
foreach(_vkm_opengl_required glm vkm_log)
    if(NOT TARGET ${_vkm_opengl_required})
        message(FATAL_ERROR
            "vkm_opengl requires the target '${_vkm_opengl_required}', which the consuming project must add "
            "before add_subdirectory(vkmOpenGL); see README.md."
        )
    endif()
endforeach()

add_subdirectory(modules)

option(VKM_OPENGL_CHECKS "Read GL's error queue after every call; may be a generator expression" OFF)

file(GLOB_RECURSE _vkm_opengl_sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/vkm_opengl/*.cpp)

add_library(${PROJECT_NAME} SHARED ${_vkm_opengl_sources})

set_target_properties(${PROJECT_NAME} PROPERTIES
    WINDOWS_EXPORT_ALL_SYMBOLS ON
)

# An include names the library: "vkm_opengl/texture/texture.h".
target_include_directories(${PROJECT_NAME} PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<INSTALL_INTERFACE:include>
)

# No OpenGL library is linked: load() gets every GL function from the lookup that the consumer gives it.
target_link_libraries(${PROJECT_NAME} PUBLIC
    vkm_opengl_glad
    glm
    vkm_log
)

target_compile_features(${PROJECT_NAME} PUBLIC cxx_std_17)

# Clang also checks the doc blocks, so a @param that names no parameter is an error.
set(_vkm_opengl_warnings
    -Wall
    -Wextra
    -Wpedantic
    -Wshadow
    -Wformat=2
    -Wnon-virtual-dtor
    -Woverloaded-virtual
)
if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    list(APPEND _vkm_opengl_warnings -Werror=documentation)
endif()
target_compile_options(${PROJECT_NAME} PRIVATE ${_vkm_opengl_warnings})

# As a generator expression, VKM_OPENGL_CHECKS can be on for some configurations.
target_compile_definitions(${PROJECT_NAME} PRIVATE
    VKM_LOG_SUFFIX="VKM-OPENGL"
    $<$<BOOL:${VKM_OPENGL_CHECKS}>:VKM_OPENGL_CHECKS>
)

option(VKM_OPENGL_BUILD_TESTS "Build the vkm_opengl test suite" OFF)
if(VKM_OPENGL_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
