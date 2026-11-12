#pragma once

#include <cstdint>

namespace Vkm::OpenGL {

/// Whether @p count items from @p first lie within @p size: first + count <= size, written so the sum cannot wrap past 32 bits to a small one that fits.
inline bool fits(uint32_t first, uint32_t count, uint32_t size) {
    return count <= size && first <= size - count;
}

} // namespace Vkm::OpenGL
