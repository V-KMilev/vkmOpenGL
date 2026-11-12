#define VKM_LOG_CATEGORY "CHECK"

#include "vkm_opengl/detail/error_handle.h"

#include <cstdint>

#include "vkm_log/assert.h"
#include "vkm_log/logger.h"

namespace Vkm::OpenGL {

void checkGLError(const char* file, int line, const char* function) {
    // GL's error codes run one apart, from GL_INVALID_ENUM to GL_CONTEXT_LOST: a bit each.
    constexpr GLenum CODES = GL_CONTEXT_LOST - GL_INVALID_ENUM + 1;
    uint32_t said   = 0;
    bool     failed = false;
    for (GLenum error = glGetError(); error != GL_NO_ERROR; error = glGetError()) {
        failed = true;
        const GLenum code  = error - GL_INVALID_ENUM;
        const bool   named = code < CODES;
        if (named && (said & (1u << code)) != 0) break;
        LOG_FATAL("VKM_OPENGL_CHECK failed at %s:%d in %s: GL error 0x%X", file, line, function, error);
        if (!named) break;
        said |= 1u << code;
    }

    if (failed) Vkm::Log::stopProgram();
}

} // namespace Vkm::OpenGL
