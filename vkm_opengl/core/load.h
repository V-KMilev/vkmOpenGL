#pragma once

#include <string>

namespace Vkm::OpenGL {

/// Any OpenGL function, before the loader casts it to its own type.
using GLFunction = void (*)();

/**
 * @brief Finds an OpenGL function by name, for the context current on the calling thread.
 *
 * glfwGetProcAddress and eglGetProcAddress fit as they are.
 */
using GLLookup = GLFunction (*)(const char* name);

/// Whether the library can run on the current context.
struct Loaded {
    bool        ok = false;
    std::string reason;      ///< Why it did not load. Empty when ok.
};

/**
 * @brief Load OpenGL's functions for the context current on this thread.
 *
 * Call it before anything else in this library.
 *
 * The context must be at least OPENGL_MAJOR.OPENGL_MINOR (version.h). One made with KHR_no_error is refused, because this library leaves mistakes that its headers do not rule out to GL's errors.
 *
 * To move to a new context, first destroy every object, fence and timer ring while the old one is current. While one still holds a GL name, load() answers no and changes nothing, because in the new context that name may belong to another object.
 *
 * It sets GL_PACK_ALIGNMENT and GL_UNPACK_ALIGNMENT to 1. Every upload and readback of the library needs them so.
 *
 * @param lookup The window library's lookup, or EGL's. Null loads nothing.
 * @return Whether it loaded, and if not, why. Never throws.
 */
Loaded load(GLLookup lookup);

} // namespace Vkm::OpenGL
