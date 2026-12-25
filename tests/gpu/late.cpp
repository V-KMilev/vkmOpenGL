#include "gpu/late.h"

#include <limits>

#include "gpu/context.h"
#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

#include "vkm_opengl/core/gl.h"

namespace Vkm::OpenGLTest {

namespace {

std::string writeShader(const std::string& declarations, const std::string& statements) {
    requireDefaultFramebuffer(1, 1);
    const auto folder = Vkm::Test::scratch() / "late";
    Vkm::Test::writeText(
        folder / "vertex.shader",
        "void main() { gl_Position = vec4(vec2(gl_VertexID & 1, gl_VertexID >> 1) * 4.0 - 1.0, 0.0, 1.0); }\n"
    );
    const std::string late = R"(uniform int steps;
uniform int mask;
uint late() {
    uint x = 1u;
    for (int i = 0; i < steps; ++i) x = x * 1664525u + 1013904223u;
    return x & uint(mask);
}
)";
    Vkm::Test::writeText(folder / "fragment.shader", late + declarations + "void main() { " + statements + " }\n");
    return folder.string();
}

} // namespace

LateDraw::LateDraw() : LateDraw("out vec4 color;\n", "color = vec4(float(late()));") {}

LateDraw::LateDraw(const std::string& declarations, const std::string& statements)
    : m_shader(writeShader(declarations, statements))
{
    glViewport(0, 0, 1, 1);
    m_shader.setUniform1i("mask", 0);
}

void LateDraw::run(int steps) {
    m_shader.setUniform1i("steps", steps);
    m_shader.bind();
    m_cover.drawArrays(GL_TRIANGLES, 0, 3);
}

void untilLate(const std::function<bool(int steps)>& attempt) {
    int steps = 1;
    while (!attempt(steps)) {
        REQUIRE(steps <= std::numeric_limits<int>::max() / 2);
        steps *= 2;
    }
}

} // namespace Vkm::OpenGLTest
