#pragma once

#include <cstdint>

namespace Vkm::OpenGL {

/**
 * @brief Whether @p count items starting at @p first end within @p size.
 *
 * The sum cannot wrap.
 */
inline bool fits(uint32_t first, uint32_t count, uint32_t size) {
    return count <= size && first <= size - count;
}

} // namespace Vkm::OpenGL
