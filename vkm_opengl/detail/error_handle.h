#pragma once

#include <vector>

#include "vkm_opengl/core/gl.h"

namespace Vkm::OpenGL {

/**
 * @brief Read GL's error queue until it is empty.
 *
 * Reading also ends at a code that was read before, because with no context current a driver may answer the same code forever.
 *
 * @return Each code that it held, once.
 */
std::vector<GLenum> takeGLErrors();

/**
 * @brief Empty GL's error queue, log each code once, and stop the program if there was one.
 *
 * @param file     The source file the check stands in.
 * @param line     From __LINE__.
 * @param function From __FUNCTION__.
 */
void checkGLError(const char* file, int line, const char* function);

} // namespace Vkm::OpenGL

/**
 * @brief Run an OpenGL call as a statement.
 *
 * With VKM_OPENGL_CHECKS, then check GL's error queue.
 *
 * To keep what a call returns, assign it inside the macro:
 *
 * @code uint32_t id = 0; VKM_OPENGL_CHECK(id = glCreateShader(type));
 * @endcode
 *
 * @param GL_CALL The OpenGL call to run and check.
 */
#ifdef VKM_OPENGL_CHECKS
    #define VKM_OPENGL_CHECK(GL_CALL)                                      \
        do {                                                               \
            GL_CALL;                                                       \
            ::Vkm::OpenGL::checkGLError(__FILE__, __LINE__, __FUNCTION__); \
        } while (0)
#else
    #define VKM_OPENGL_CHECK(GL_CALL) \
        do {                          \
            GL_CALL;                  \
        } while (0)
#endif
