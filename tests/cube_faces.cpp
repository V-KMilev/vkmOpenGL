// The cube map's faces, as the specification's face-selection table gives them, and a face outside them refused.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

#include <glm/glm.hpp>

#include "vkm_log/assert.h"

#include "vkm_opengl/texture/cube_faces.h"

#include "refused.h"
#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

using Vkm::OpenGLTest::REFUSED;

TEST("face i's view looks down GL's face i from the eye, up as the specification's table, near the origin or far from it") {
    // On face i, t grows with -ry for the X and Z faces, with +rz on +Y and -rz on -Y.
    const glm::vec3 directions[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    const glm::vec3 ups[6]        = {{0, -1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}, {0, -1, 0}, {0, -1, 0}};
    // Far out, each coordinate just short of a power of two, so a step to its face's neighbor crosses into coarser floats and rounds.
    const glm::vec3 eyes[2] = {{2.0f, -3.0f, 5.0f}, {8191.9f, -131071.9f, 65535.9f}};
    const float     step    = std::numeric_limits<float>::epsilon();
    for (const glm::vec3& eye : eyes) {
        // Each step rounds to half a float's last place at its scale: four last places of the eye's largest coordinate bound where its neighbor lands, four of 1 a direction.
        const float scale = std::max({std::abs(eye.x), std::abs(eye.y), std::abs(eye.z)}) + 1.0f;
        for (uint32_t i = 0; i < 6; ++i) {
            const glm::mat4 view = Vkm::OpenGL::cubeFaceView(i, eye);
            CHECK_NEAR(glm::vec3(view * glm::vec4(eye + directions[i], 1.0f)), glm::vec3(0, 0, -1), 4.0f * step * scale);
            CHECK_NEAR(glm::vec3(view * glm::vec4(ups[i], 0.0f)), glm::vec3(0, 1, 0), 4.0f * step);
        }
    }
}

TEST("a face outside 0 to 5 gives the identity, and stops the program with the library's asserts on") {
    const auto view = [](uint32_t face) {
        return Vkm::Test::inChild([face] { Vkm::OpenGL::cubeFaceView(face, glm::vec3(0.0f)); });
    };
    CHECK(view(5) == Vkm::Test::Ended::Returned);
    CHECK(view(6) == REFUSED);
    if (Vkm::Log::ASSERTS) return;
    CHECK(Vkm::OpenGL::cubeFaceView(6, glm::vec3(1.0f)) == glm::mat4(1.0f));
    CHECK(Vkm::OpenGL::cubeFaceView(UINT32_MAX, glm::vec3(1.0f)) == glm::mat4(1.0f));
    CHECK(Vkm::Test::countInLog("cube face 6, of 0 to 5") == 2);
    CHECK(Vkm::Test::countInLog("cube face 4294967295, of 0 to 5") == 1);
}
