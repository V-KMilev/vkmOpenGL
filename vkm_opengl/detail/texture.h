#pragma once

#include <cstdint>

namespace Vkm::OpenGL {

/**
 * @brief Whether @p level is one of a texture's @p levels: a guard, which with the library's asserts off logs one that is not.
 *
 * @param level  The level a call names.
 * @param levels The texture's: 0 for no texture, which refuses every level.
 * @return Whether the call goes on.
 */
[[nodiscard]] bool levelHeld(uint32_t level, uint32_t levels);

/**
 * @brief Whether @p layer is one of a level's @p layers: a guard, which with the library's asserts off logs one that is not.
 *
 * @param layer  The layer a call names.
 * @param layers The level's, as Texture::layers() counts them.
 * @return Whether the call goes on.
 */
[[nodiscard]] bool layerHeld(uint32_t layer, uint32_t layers);

} // namespace Vkm::OpenGL
