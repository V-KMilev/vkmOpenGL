# The tests in this folder need no GL context. Those that need one are in gpu/. README.md, "Tests", says how to run them.

if(NOT TARGET vkm_test)
    message(FATAL_ERROR
        "vkm_opengl's suite requires the target 'vkm_test', which the consuming project must add before "
        "add_subdirectory(vkmOpenGL) with VKM_OPENGL_BUILD_TESTS on; see README.md."
    )
endif()

# Adds a test program from its sources. CTest labels its tests vkm_opengl, and with the labels in ARGN.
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
    # Windows looks for a program's DLLs beside it. They are copied before it links, because a DLL that is rebuilt with the same exports does not relink the program.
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

# gpu/context.h makes the context, through EGL.
find_package(OpenGL QUIET COMPONENTS EGL)
if(TARGET OpenGL::EGL)
    # log.cpp holds the suite's hooks.
    file(GLOB _vkm_opengl_gpu_test_sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/gpu/*.cpp)
    list(APPEND _vkm_opengl_gpu_test_sources ${CMAKE_CURRENT_SOURCE_DIR}/log.cpp)
    _vkm_opengl_suite(vkm_opengl_gpu_tests "${_vkm_opengl_gpu_test_sources}" gpu)
    target_link_libraries(vkm_opengl_gpu_tests PRIVATE OpenGL::EGL)
endif()

# These check the library as a consumer builds it.
vkm_test_includes("vkm_opengl: every file includes only headers that it is allowed to" ${PROJECT_NAME}
    ALLOW "glad/gl.h in gl.h" "glm/.*" "vkm_log/.*"
)
vkm_test_consumer("vkm_opengl: a project can add the library, and is told when glm or vkm_log is missing" ${PROJECT_NAME}
    REQUIRES glm vkm_log
)
vkm_test_calls("vkm_opengl: the library checks its calls for errors only when VKM_OPENGL_CHECKS is on" ${PROJECT_NAME} "Vkm::OpenGL::checkGLError"
    CALLED $<BOOL:${VKM_OPENGL_CHECKS}>
)
