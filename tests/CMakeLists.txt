# vkm_opengl's own tests: TEST("what works") in tests/<topic>.cpp (vkm_test/check.h). Each runs in a process of its own and is a ctest of its own, named "vkm_opengl: <what works>" and labeled vkm_opengl, so `ctest -L vkm_opengl` runs the suite in a consumer's tree too, with -C <config> under a multi-config generator. Beside them, checks of the library as a consumer builds it: its includes, its CMake, its checks flag.
#
# What runs without a GL context runs anywhere; what needs one is in gpu/, below.

if(NOT TARGET vkm_test)
    message(FATAL_ERROR
        "vkm_opengl's suite requires the target 'vkm_test', which the consuming project must add before "
        "add_subdirectory(vkmOpenGL) with VKM_OPENGL_BUILD_TESTS on; see README.md."
    )
endif()

# A suite: its tests on vkmTest, as the library builds, each a ctest labeled vkm_opengl and ARGN's labels. The checks flag, as a test of the error check reads it.
function(_vkm_opengl_suite target sources)
    add_executable(${target} ${sources})
    target_link_libraries(${target} PRIVATE
        ${PROJECT_NAME}
        vkm_test
    )
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(${target} PRIVATE
        VKM_TEST_SUITE="vkm_opengl"
        $<$<BOOL:${VKM_OPENGL_CHECKS}>:VKM_OPENGL_CHECKS>
    )
    target_compile_options(${target} PRIVATE ${_vkm_opengl_warnings})
    # Windows finds the DLLs a program needs beside it: the library's and vkm_log's, each built in a folder of its own. Copied at every build of the program, before its link, a build of it alone too: a DLL rebuilt with the same exports relinks no program, so a copy after the program's link would leave the old one.
    if(WIN32)
        add_custom_target(${target}_dlls
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_RUNTIME_DLLS:${target}>
                $<TARGET_FILE_DIR:${target}>
            COMMAND_EXPAND_LISTS
        )
        add_dependencies(${target}_dlls ${PROJECT_NAME} vkm_log)
        add_dependencies(${target} ${target}_dlls)
    endif()
    vkm_discover_tests(${target} vkm_opengl LABELS ${ARGN})
endfunction()

file(GLOB _vkm_opengl_test_sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)
_vkm_opengl_suite(vkm_opengl_tests "${_vkm_opengl_test_sources}")

# What needs a context, in a binary of its own: each test makes an OpenGL context through EGL's device platform (gpu/context.h), so it runs on a GPU with no display, and is skipped, saying why, on a machine with none (or fails where VKM_GPU_REQUIRED=1). Built only where EGL is; labeled gpu as well.
find_package(OpenGL QUIET COMPONENTS EGL)
if(TARGET OpenGL::EGL)
    # gpu/'s tests and the suite's hooks, log.cpp, which the first binary's glob takes already.
    file(GLOB _vkm_opengl_gpu_test_sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/gpu/*.cpp)
    list(APPEND _vkm_opengl_gpu_test_sources ${CMAKE_CURRENT_SOURCE_DIR}/log.cpp)
    _vkm_opengl_suite(vkm_opengl_gpu_tests "${_vkm_opengl_gpu_test_sources}" gpu)
    target_link_libraries(vkm_opengl_gpu_tests PRIVATE OpenGL::EGL)
endif()

# The library as a consumer builds it.
vkm_test_includes("vkm_opengl: every include is its own, the standard library's, glm's or vkmLog's, glad's in core/gl.h alone, and no public header includes a private one" ${PROJECT_NAME}
    ALLOW "glad/gl.h in gl.h" "glm/.*" "vkm_log/.*"
)
vkm_test_consumer("vkm_opengl: a consumer adds it after glm and vkm_log, and without either it stops and says which" ${PROJECT_NAME}
    REQUIRES glm vkm_log
)
vkm_test_calls("vkm_opengl: GL's error queue is read after a call as VKM_OPENGL_CHECKS says" ${PROJECT_NAME} "Vkm::OpenGL::checkGLError"
    CALLED $<BOOL:${VKM_OPENGL_CHECKS}>
)
