// What the draws of a vertex array reach, read back from a default framebuffer one row of pixels high.

#include <cstdint>
#include <string>

#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/shader/shader.h"
#include "vkm_opengl/vertex/vertex_array.h"

#include "gpu/context.h"
#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

using namespace Vkm::OpenGL;

namespace {

constexpr int PIXELS = 4;

constexpr const char* ROW_VERTEX = R"(void main() {
    gl_Position = vec4(-0.75 + 0.5 * float(gl_VertexID), 0.0, 0.0, 1.0);
}
)";  ///< Vertex i is a point at pixel i of the row.
constexpr const char* WHITE = "out vec4 color;\nvoid main() { color = vec4(1.0); }\n";

void clearRow() {
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
}

std::string rowFolder() {
    const auto folder = Vkm::Test::scratch() / "row";
    Vkm::Test::writeText(folder / "vertex.shader", ROW_VERTEX);
    Vkm::Test::writeText(folder / "fragment.shader", WHITE);
    return folder.string();
}

std::string row() {
    uint8_t rgba[PIXELS * 4] = {};
    glReadPixels(0, 0, PIXELS, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    std::string pixels;
    for (int i = 0; i < PIXELS; ++i) pixels += rgba[i * 4] == 255 ? '#' : '.';
    return pixels;
}

} // namespace

TEST("a draw reaches the vertices that it is given and no others") {
    Vkm::OpenGLTest::requireDefaultFramebuffer(PIXELS, 1);
    glViewport(0, 0, PIXELS, 1);
    const Shader points(rowFolder());
    points.bind();

    const uint32_t indices[PIXELS] = {0, 1, 2, 3};
    const Buffer indexBuffer("indices", sizeof(indices), indices);
    VertexArray array("row");
    array.setIndexBuffer(indexBuffer);
    const auto drawn = [](const auto& draw) {
        clearRow();
        draw();
        return row();
    };
    CHECK(drawn([&] { array.drawElementsBaseVertex(GL_POINTS, 1, 2, 0); }) == "..#.");
    CHECK(drawn([&] { array.drawElementsBaseVertex(GL_POINTS, 1, 1, 2); }) == "...#");

    const uint32_t firsts[2] = {0, 2};
    const uint32_t counts[2] = {1, 2};
    CHECK(drawn([&] { array.multiDrawArrays(GL_POINTS, firsts, counts, 2); }) == "#.##");

    // One point each, at pixels 0, 2 and 3. The span holds the first two.
    const DrawElementsIndirectCommand commands[3] = {{1, 1, 0, 0, 0}, {1, 1, 2, 0, 0}, {1, 1, 3, 0, 0}};
    const Buffer list("commands", sizeof(commands), commands);
    const BufferSpan two = list.span(0, 2 * sizeof(DrawElementsIndirectCommand));
    CHECK(drawn([&] { array.multiDrawElementsIndirect(GL_POINTS, two); }) == "#.#.");
}

TEST("an attribute has the kind that it was given, and a binding its divisor") {
    Vkm::OpenGLTest::requireContext();
    VertexArray array("kinds");
    array.setAttribute(0, 0, 4, GL_UNSIGNED_BYTE, 0, AttributeKind::Normalized);
    array.setAttribute(1, 0, 1, GL_UNSIGNED_INT, 4, AttributeKind::Integer);
    array.setAttribute(2, 1, 2, GL_FLOAT, 0);
    array.setDivisor(0, 1);
    const auto attribute = [&array](GLuint index, GLenum name) {
        GLint value = 0;
        glGetVertexArrayIndexediv(array.id(), index, name, &value);
        return value;
    };
    CHECK(attribute(0, GL_VERTEX_ATTRIB_ARRAY_NORMALIZED) == GL_TRUE);
    CHECK(attribute(0, GL_VERTEX_ATTRIB_ARRAY_INTEGER) == GL_FALSE);
    CHECK(attribute(1, GL_VERTEX_ATTRIB_ARRAY_INTEGER) == GL_TRUE);
    CHECK(attribute(2, GL_VERTEX_ATTRIB_ARRAY_NORMALIZED) == GL_FALSE);
    CHECK(attribute(2, GL_VERTEX_ATTRIB_ARRAY_INTEGER) == GL_FALSE);
    CHECK(attribute(0, GL_VERTEX_ATTRIB_ARRAY_DIVISOR) == 1);
    CHECK(attribute(1, GL_VERTEX_ATTRIB_ARRAY_DIVISOR) == 1);
    CHECK(attribute(2, GL_VERTEX_ATTRIB_ARRAY_DIVISOR) == 0);
}
