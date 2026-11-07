#define VKM_LOG_CATEGORY "TEXTURE"

#include "vkm_opengl/texture/cube_faces.h"

#include <glm/gtc/matrix_transform.hpp>

#include "vkm_log/assert.h"

namespace Vkm::OpenGL {

namespace {

struct CubeFace {
    glm::vec3 dir = glm::vec3(0.0f);  ///< Out through the center of the face.
    glm::vec3 up  = glm::vec3(0.0f);  ///< Up in the face, as GL samples it.
};

const CubeFace CUBE_FACES[6] = {
    {{ 1.0f,  0.0f,  0.0f}, {0.0f, -1.0f,  0.0f}},
    {{-1.0f,  0.0f,  0.0f}, {0.0f, -1.0f,  0.0f}},
    {{ 0.0f,  1.0f,  0.0f}, {0.0f,  0.0f,  1.0f}},
    {{ 0.0f, -1.0f,  0.0f}, {0.0f,  0.0f, -1.0f}},
    {{ 0.0f,  0.0f,  1.0f}, {0.0f, -1.0f,  0.0f}},
    {{ 0.0f,  0.0f, -1.0f}, {0.0f, -1.0f,  0.0f}},
};

} // namespace

glm::mat4 cubeFaceView(uint32_t face, const glm::vec3& eye) {
    if (!VKM_GUARD(face < 6, "cube face %u, of 0 to 5", face)) return glm::mat4(1.0f);
    return glm::lookAt(eye, eye + CUBE_FACES[face].dir, CUBE_FACES[face].up);
}

} // namespace Vkm::OpenGL
