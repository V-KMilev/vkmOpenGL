#pragma once

#include <string>

namespace Vkm::OpenGL {

/// An OpenGL function as a lookup answers it, before the loader casts it to its own type.
using GLFunction = void (*)();

/// The consumer's lookup of an OpenGL function by name, for the context current on the calling thread: glfwGetProcAddress or eglGetProcAddress as they are.
using GLLookup = GLFunction (*)(const char* name);

/// What load() found: whether the current context can run this library, and why not.
struct Loaded {
    bool        ok = false;  ///< Whether it loaded.
    std::string reason;      ///< Why not, when not; empty when ok.
};

/**
 * @brief Load OpenGL's functions through @p lookup for the context current on this thread, check its version, and start what the library remembers of GL anew.
 *
 * Call once a context is current, before the first call into this library, and again for a context made after it, once every object made in the last is destroyed while that one was current: what the library remembered of the last one is forgotten. While an object or a fence of it holds a name, which may be another's in this one, it answers no and changes nothing. The context must be at least OPENGL_MAJOR.OPENGL_MINOR (version.h), and not made with KHR_no_error: what no header of this library rules out is left to GL's errors, which such a context does not report.
 *
 * Loaded, it sets GL_PACK_ALIGNMENT and GL_UNPACK_ALIGNMENT to 1: every upload and readback of the library takes rows of pixels tightly packed, which a consumer that sets either again breaks.
 *
 * @param lookup Finds each function by name: the window's own lookup, so a context from any window or from EGL loads alike; null loads nothing, saying so.
 * @return Whether it loaded, and why not. Never throws.
 */
Loaded load(GLLookup lookup);

} // namespace Vkm::OpenGL
