// What the draws of a vertex array reach, read back from a default framebuffer one row of pixels high.

#include <cstdint>
#include <functional>
#include <string>

#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/shader/shader.h"
#include "vkm_opengl/vertex/vertex_array.h"

#include "gpu/context.h"
#include "refused.h"
#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

using namespace Vkm::OpenGL;
using Vkm::OpenGLTest::REFUSED;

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

TEST("an indexed draw starts at the first index and adds the base vertex that it is given") {
    Vkm::OpenGLTest::requireDefaultFramebuffer(PIXELS, 1);
    glViewport(0, 0, PIXELS, 1);
    const Shader points(rowFolder());
    points.bind();

    const uint32_t indices[PIXELS] = {0, 1, 2, 3};
    const Buffer indexBuffer("indices", sizeof(indices), indices);
    VertexArray array("row");
    array.setIndexBuffer(indexBuffer);

    const auto drawnFrom = [&array](uint32_t firstIndex, int32_t baseVertex) {
        constexpr uint32_t ONE_POINT = 1;
        clearRow();
        array.drawElementsBaseVertex(GL_POINTS, ONE_POINT, firstIndex, baseVertex);
        return row();
    };
    CHECK(drawnFrom(2, 0) == "..#.");
    CHECK(drawnFrom(1, 2) == "...#");
}

TEST("a multi-draw draws each run of vertices and nothing between them") {
    Vkm::OpenGLTest::requireDefaultFramebuffer(PIXELS, 1);
    glViewport(0, 0, PIXELS, 1);
    const Shader points(rowFolder());
    points.bind();
    const VertexArray array("row");
    const uint32_t firsts[2] = {0, 2};
    const uint32_t counts[2] = {1, 2};
    clearRow();
    array.multiDrawArrays(GL_POINTS, firsts, counts, 2);
    CHECK(row() == "#.##");
}

TEST("an indirect multi-draw draws the commands of its span and none past it") {
    Vkm::OpenGLTest::requireDefaultFramebuffer(PIXELS, 1);
    glViewport(0, 0, PIXELS, 1);
    const Shader points(rowFolder());
    points.bind();
    const uint32_t indices[PIXELS] = {0, 1, 2, 3};
    const Buffer indexBuffer("indices", sizeof(indices), indices);
    VertexArray array("row");
    array.setIndexBuffer(indexBuffer);
    // One point each, at pixels 0, 2 and 3. The span holds the first two.
    const DrawElementsIndirectCommand commands[3] = {{1, 1, 0, 0, 0}, {1, 1, 2, 0, 0}, {1, 1, 3, 0, 0}};
    const Buffer list("commands", sizeof(commands), commands);
    clearRow();
    array.multiDrawElementsIndirect(GL_POINTS, list.span(0, 2 * sizeof(DrawElementsIndirectCommand)));
    CHECK(row() == "#.#.");
}

TEST("a vertex array given an empty span or an empty list draws nothing and changes no binding") {
    Vkm::OpenGLTest::requireDefaultFramebuffer(PIXELS, 1);
    const Shader points(rowFolder());
    points.bind();
    const uint32_t indices[PIXELS] = {0, 1, 2, 3};
    const Buffer indexBuffer("indices", sizeof(indices), indices);
    VertexArray array("row");
    array.setIndexBuffer(indexBuffer);
    array.setVertexBuffer(0, indexBuffer.span(), sizeof(uint32_t));
    const DrawElementsIndirectCommand command = {1, 1, 0, 0, 0};
    const Buffer list("commands", sizeof(command), &command);
    array.multiDrawElementsIndirect(GL_POINTS, list.span());

    clearRow();
    array.setVertexBuffer(0, {}, sizeof(uint32_t));
    array.multiDrawElementsIndirect(GL_POINTS, {});
    const VertexArray other("other");
    other.multiDrawArrays(GL_POINTS, nullptr, nullptr, 0);
    CHECK(row() == "....");
    GLint fed = 0;
    glGetVertexArrayIndexediv(array.id(), 0, GL_VERTEX_BINDING_BUFFER, &fed);
    CHECK(static_cast<GLuint>(fed) == indexBuffer.id());
    GLint drawn = 0;
    glGetIntegerv(GL_DRAW_INDIRECT_BUFFER_BINDING, &drawn);
    CHECK(static_cast<GLuint>(drawn) == list.id());
    GLint bound = 0;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &bound);
    CHECK(static_cast<GLuint>(bound) == array.id());
    CHECK(glGetError() == GL_NO_ERROR);
    CHECK(Vkm::Test::logText().empty());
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

TEST("a vertex array refuses an attribute, a list or a span of commands that it cannot use") {
    const auto use = [](const std::function<void(VertexArray&)>& refused) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireDefaultFramebuffer(PIXELS, 1);
            glViewport(0, 0, PIXELS, 1);
            const Shader points(rowFolder());
            points.bind();
            const uint32_t index = 0;
            const Buffer   indexBuffer("indices", sizeof(index), &index);
            VertexArray    array("row");
            array.setIndexBuffer(indexBuffer);
            clearRow();
            refused(array);
            CHECK(row() == "....");
            GLint size = 0;
            glGetVertexArrayIndexediv(array.id(), 0, GL_VERTEX_ATTRIB_ARRAY_SIZE, &size);
            CHECK(size == 4);
            CHECK(glGetError() == GL_NO_ERROR);
        });
    };
    Vkm::OpenGLTest::requireChildContext([] { Vkm::OpenGLTest::requireDefaultFramebuffer(PIXELS, 1); });
    CHECK(use([](VertexArray& array) { array.setAttribute(0, 0, 5, GL_FLOAT, 0); }) == REFUSED);
    CHECK(use([](VertexArray& array) { array.setAttribute(0, 0, 0, GL_FLOAT, 0); }) == REFUSED);
    CHECK(use([](VertexArray& array) {
        const uint32_t counts[2] = {1, 2};
        array.multiDrawArrays(GL_POINTS, nullptr, counts, 2);
    }) == REFUSED);
    CHECK(use([](VertexArray& array) {
        const uint32_t firsts[2] = {0, 2};
        array.multiDrawArrays(GL_POINTS, firsts, nullptr, 2);
    }) == REFUSED);
    CHECK(use([](VertexArray& array) {
        // One whole command, and half of the next.
        const DrawElementsIndirectCommand commands[2] = {{1, 1, 0, 0, 0}, {1, 1, 0, 0, 0}};
        const Buffer list("commands", sizeof(commands), commands);
        array.multiDrawElementsIndirect(GL_POINTS, list.span(0, 30));
    }) == REFUSED);
    CHECK(Vkm::Test::countInLog("attribute 0 of 5 values, not 1 to 4") == 1);
    CHECK(Vkm::Test::countInLog("attribute 0 of 0 values, not 1 to 4") == 1);
    CHECK(Vkm::Test::countInLog("2 runs drawn from a null list of firsts or of counts") == 2);
    CHECK(Vkm::Test::countInLog("draw commands of 30 bytes, not a whole number of 20 byte commands") == 1);
}

TEST("an empty vertex array refuses a vertex buffer, an index buffer or a buffer of draws") {
    const auto use = [](const std::function<void(VertexArray&)>& refused) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireDefaultFramebuffer(PIXELS, 1);
            glViewport(0, 0, PIXELS, 1);
            const Shader points(rowFolder());
            points.bind();
            VertexArray none;
            clearRow();
            refused(none);
            CHECK(row() == "....");
            CHECK(glGetError() == GL_NO_ERROR);
        });
    };
    const uint32_t index = 0;
    const DrawElementsIndirectCommand command{1, 1, 0, 0, 0};
    Vkm::OpenGLTest::requireChildContext([] { Vkm::OpenGLTest::requireDefaultFramebuffer(PIXELS, 1); });
    CHECK(use([](VertexArray& none) {
        const Buffer vertices("vertices", 16);
        none.setVertexBuffer(0, vertices.span(), 16);
    }) == REFUSED);
    CHECK(use([&](VertexArray& none) {
        const Buffer indices("indices", sizeof(index), &index);
        none.setIndexBuffer(indices);
    }) == REFUSED);
    CHECK(use([&](VertexArray& none) {
        const Buffer commands("commands", sizeof(command), &command);
        none.multiDrawElementsIndirect(GL_POINTS, commands.span());
    }) == REFUSED);
    const char* calls[] = {
        "setVertexBuffer",
        "setIndexBuffer",
        "multiDrawElementsIndirect",
    };
    for (const char* call : calls) {
        CHECK(Vkm::Test::countInLog(std::string(call) + " on a vertex array holding no name") == 1);
    }
}
