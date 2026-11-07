#pragma once

#include <cstdint>

#include <glm/glm.hpp>

namespace Vkm::OpenGL {

/**
 * @brief The view matrix looking down face @p face from @p eye.
 *
 * Faces are in OpenGL's order (+X, -X, +Y, -Y, +Z, -Z): face @c i is GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, and its up is the axis the face's t grows along in the specification's face-selection table, so a face drawn through it is sampled as drawn, not turned. The projection is the caller's: a 90-degree square frustum, at a near and far of its own.
 *
 * @param face The cube face, 0-5 in GL's order; with the library's asserts off, another gives the identity.
 * @param eye  Where the cube is seen from: a probe's position, or the origin.
 * @return The view matrix.
 */
glm::mat4 cubeFaceView(uint32_t face, const glm::vec3& eye);

} // namespace Vkm::OpenGL
