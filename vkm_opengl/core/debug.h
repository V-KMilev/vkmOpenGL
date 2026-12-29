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

/**
 * @brief Whether the driver has run out of memory since this was last asked.
 *
 * It empties OpenGL's error queue, and logs any other error that it finds there. The question can wait for the driver's own thread, so ask it once a world has loaded, not in every frame.
 *
 * @return True when something made since then has no memory behind it.
 */
bool ranOutOfMemory();

} // namespace Vkm::OpenGL
