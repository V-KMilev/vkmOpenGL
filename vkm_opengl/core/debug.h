#pragma once

namespace Vkm::OpenGL {

/**
 * @brief Log the messages of OpenGL's debug output.
 *
 * Call it after load().
 *
 * A message may come after the call that caused it, and from a thread of the driver's own.
 */
void enableGLDebugLogging();

} // namespace Vkm::OpenGL
