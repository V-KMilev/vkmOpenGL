#pragma once

#include "vkm_opengl/core/gl.h"

namespace Vkm::OpenGL {

/**
 * @brief Drain the OpenGL error queue, logging each error, and stop the program if there was any.
 *
 * GL queues errors rather than holding one, so this reads until the queue is empty, logging each code once: one left would surface at some unrelated later check. A code read again, or a value GL names no error, ends the reading, so it ends within one read past GL's eight codes, though a queue that does not drain, as with no context current on Windows, answers one code forever.
 *
 * @param file     Source file the check is performed from.
 * @param line     __LINE__ where the check stands.
 * @param function __FUNCTION__ where the check stands.
 */
void checkGLError(const char* file, int line, const char* function);

} // namespace Vkm::OpenGL

/**
 * @brief Run an OpenGL call and check the error queue immediately after it.
 *
 * A statement, not an expression: the body is wrapped so that `if (cond) VKM_OPENGL_CHECK(glFoo());` binds the check to the branch instead of running it unconditionally. A call whose result is needed assigns inside the macro rather than around it:
 *
 * @code uint32_t id = 0; VKM_OPENGL_CHECK(id = glCreateShader(type));
 * @endcode
 *
 * Built without VKM_OPENGL_CHECKS, the check is dropped but the statement keeps its shape, so control flow cannot differ between configurations. The check follows that flag alone, never NDEBUG: each one is a round trip to a driver that may run on a thread of its own.
 *
 * @param GL_CALL The OpenGL call to execute and check.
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
