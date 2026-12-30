#define VKM_LOG_CATEGORY "CHECK"

#include "vkm_opengl/detail/error_handle.h"

#include <algorithm>
#include <vector>

#include "vkm_log/assert.h"
#include "vkm_log/logger.h"

namespace Vkm::OpenGL {

std::vector<GLenum> takeGLErrors() {
    std::vector<GLenum> taken;
    for (GLenum error = glGetError(); error != GL_NO_ERROR; error = glGetError()) {
        if (std::find(taken.begin(), taken.end(), error) != taken.end()) break;
        taken.push_back(error);
    }
    return taken;
}

void checkGLError(const char* file, int line, const char* function) {
    const std::vector<GLenum> errors = takeGLErrors();
    for (const GLenum error : errors) {
        LOG_FATAL("VKM_OPENGL_CHECK failed at %s:%d in %s: GL error 0x%X", file, line, function, error);
    }
    if (!errors.empty()) Vkm::Log::stopProgram();
}

} // namespace Vkm::OpenGL
