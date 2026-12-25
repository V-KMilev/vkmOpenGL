#pragma once

#include <cstdint>

#include <glm/glm.hpp>

namespace Vkm::OpenGL {

/**
 * @brief The view matrix that looks from @p eye down one face of a cube map.
 *
 * Its up is the axis along which the face's t grows, so a face drawn through it is sampled as it was drawn.
 *
 * Use it with a square projection of 90 degrees.
 *
 * @param face 0 to 5 in GL's order: +X, -X, +Y, -Y, +Z, -Z. With the library's asserts off, any other gives the identity matrix.
 * @param eye  The point the cube is seen from.
 * @return The view matrix.
 */
glm::mat4 cubeFaceView(uint32_t face, const glm::vec3& eye);

} // namespace Vkm::OpenGL
