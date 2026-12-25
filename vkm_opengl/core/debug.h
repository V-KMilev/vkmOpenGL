#pragma once

namespace Vkm::OpenGL {

/**
 * @brief Log the messages of OpenGL's debug output.
 *
 * Call it after load().
 *
 * A message may come after the call that caused it, and from a thread of the driver's own. A driver may send none to a context that was not made for debugging (GLFW_OPENGL_DEBUG_CONTEXT, EGL_CONTEXT_OPENGL_DEBUG).
 */
void enableGLDebugLogging();

} // namespace Vkm::OpenGL
