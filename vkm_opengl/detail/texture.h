#pragma once

#include <cstdint>

#include "vkm_opengl/core/gl.h"

namespace Vkm::OpenGL {

/**
 * @brief Check that a texture has level @p level (VKM_GUARD).
 *
 * @param level  The level a call asks for.
 * @param levels How many the texture has. An empty one has 0, so every level is refused.
 * @return Whether the call may go on.
 */
[[nodiscard]] bool levelHeld(uint32_t level, uint32_t levels);

/**
 * @brief Check that a level of a texture has layer @p layer (VKM_GUARD).
 *
 * @param layer  The layer a call asks for.
 * @param layers How many the level has, as Texture::layers() counts them.
 * @return Whether the call may go on.
 */
[[nodiscard]] bool layerHeld(uint32_t layer, uint32_t layers);

/**
 * @brief The bytes of one value of @p type, a GL pixel type: a channel, or a whole pixel of a packed type.
 *
 * 0 for an unknown type, which no check then refuses.
 */
uint32_t datumBytes(GLenum type);

/**
 * @brief The bytes of one pixel in a transfer.
 *
 * 0 for an unknown format or type, which no check then refuses.
 */
uint32_t pixelBytes(GLenum format, GLenum type);

} // namespace Vkm::OpenGL
