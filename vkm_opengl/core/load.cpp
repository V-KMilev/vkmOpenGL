#include "vkm_opengl/core/load.h"

#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/version.h"
#include "vkm_opengl/detail/state.h"

namespace Vkm::OpenGL {

namespace {

constexpr GLint NO_ERROR_BIT = 0x8;  ///< GL_CONTEXT_FLAG_NO_ERROR_BIT, which the 4.5 loader does not name.

} // namespace

Loaded load(GLLookup lookup) {
    if (lookup == nullptr) return {false, "load() is given no lookup of OpenGL's functions"};
    if (state().names > 0) {
        return {false, "names of the context loaded last are held yet (" + std::to_string(state().names)
            + "): each object, fence or timer ring holding one goes first, while that context is current"};
    }
    // glad answers the context's version, or 0 when nothing loaded.
    const int version = gladLoadGL(lookup);
    if (version == 0) {
        return {false, "no OpenGL loads through the lookup given: no context is current on this thread, "
            "or the lookup finds none of its functions"};
    }
    const int major = GLAD_VERSION_MAJOR(version);
    const int minor = GLAD_VERSION_MINOR(version);
    if (major < OPENGL_MAJOR || (major == OPENGL_MAJOR && minor < OPENGL_MINOR)) {
        const std::string named = reinterpret_cast<const char*>(glGetString(GL_VERSION));
        return {false, "the context is OpenGL " + named + ", older than the " + std::to_string(OPENGL_MAJOR)
            + "." + std::to_string(OPENGL_MINOR) + " core this library needs"};
    }
    GLint flags = 0;
    glGetIntegerv(GL_CONTEXT_FLAGS, &flags);
    if ((flags & NO_ERROR_BIT) != 0) {
        return {false, "the context is made with KHR_no_error, which reports no error: "
            "this library leaves to GL's errors what its headers do not rule out"};
    }

    resetState();
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    return {true, {}};
}

} // namespace Vkm::OpenGL
