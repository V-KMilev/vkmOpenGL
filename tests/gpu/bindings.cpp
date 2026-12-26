// What the library remembers of bindings and names, read back from GL.

#include <EGL/egl.h>

#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <utility>

#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/load.h"
#include "vkm_opengl/detail/state.h"
#include "vkm_opengl/shader/shader.h"
#include "vkm_opengl/target/frame_buffer.h"
#include "vkm_opengl/texture/texture.h"
#include "vkm_opengl/vertex/vertex_array.h"

#include "gpu/context.h"
#include "refused.h"
#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

using namespace Vkm::OpenGL;
using Vkm::OpenGLTest::REFUSED;

namespace {

GLuint boundOf(GLenum name) {
    GLint value = 0;
    glGetIntegerv(name, &value);
    return static_cast<GLuint>(value);
}

std::string pointFolder(const std::string& name) {
    const auto folder = Vkm::Test::scratch() / name;
    Vkm::Test::writeText(folder / "vertex.shader", "void main() { gl_Position = vec4(vec3(0.0), 1.0); }\n");
    Vkm::Test::writeText(folder / "fragment.shader", "out vec4 color;\nvoid main() { color = vec4(1.0); }\n");
    return folder.string();
}

std::string placedFolder(const std::string& name) {
    const auto folder = Vkm::Test::scratch() / name;
    Vkm::Test::writeText(
        folder / "vertex.shader",
        "layout(location = 0) in float x;\nvoid main() { gl_Position = vec4(x, 0.0, 0.0, 1.0); }\n"
    );
    Vkm::Test::writeText(folder / "fragment.shader", "out vec4 color;\nvoid main() { color = vec4(1.0); }\n");
    return folder.string();
}

constexpr TextureShape SMALL      = {GL_TEXTURE_2D, GL_RGBA8, 4, 4};  ///< With no mip chain.
constexpr const char*  NOT_REUSED = "the driver did not hand a deleted name out again";

GLuint attachedTo(const FrameBuffer& framebuffer, GLenum point) {
    GLint name = 0;
    glGetNamedFramebufferAttachmentParameteriv(
        framebuffer.id(),
        point,
        GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME,
        &name
    );
    return static_cast<GLuint>(name);
}

} // namespace

TEST("a new object is bound even when it has the name of a deleted one") {
    Vkm::OpenGLTest::requireDefaultFramebuffer(4, 1);
    glViewport(0, 0, 4, 1);
    bool everyReused = true;
    // Binds an object, deletes it and binds a new one, which is told apart only when the driver gave it the same name.
    const auto check = [&](const char* what, const auto& make, const auto& bind, const auto& isBound) {
        std::printf("  %s\n", what);
        GLuint deleted = 0;
        {
            const auto first = make();
            bind(first);
            deleted = first.id();
        }
        const auto second = make();
        if (second.id() != deleted) {
            everyReused = false;
            return;
        }
        bind(second);
        CHECK(isBound(second.id()));
    };

    glActiveTexture(GL_TEXTURE3);
    check(
        "a texture",
        [] { return Texture("texture", SMALL); },
        [](const Texture& texture) { texture.bindSlot(3); },
        [](GLuint name) { return boundOf(GL_TEXTURE_BINDING_2D) == name; }
    );
    check(
        "a framebuffer",
        [] { return FrameBuffer("target"); },
        [](const FrameBuffer& target) { target.bind(); },
        [](GLuint name) { return boundOf(GL_DRAW_FRAMEBUFFER_BINDING) == name; }
    );

    const Shader placed(placedFolder("placed"));
    placed.bind();
    check(
        "a vertex array",
        [] { return VertexArray("array"); },
        [](const VertexArray& array) { array.drawArrays(GL_POINTS, 0, 1); },
        [](GLuint name) { return boundOf(GL_VERTEX_ARRAY_BINDING) == name; }
    );

    const uint32_t index = 0;
    const Buffer indices("indices", sizeof(index), &index);
    VertexArray array("array");
    array.setIndexBuffer(indices);
    // It has no instances, so each draw of it draws nothing.
    const DrawElementsIndirectCommand none;
    check(
        "a buffer of commands",
        [&none] { return Buffer("commands", sizeof(none), &none); },
        [&array](const Buffer& commands) { array.multiDrawElementsIndirect(GL_POINTS, commands.span()); },
        [](GLuint name) { return boundOf(GL_DRAW_INDIRECT_BUFFER_BINDING) == name; }
    );

    // GL reports a deleted buffer's name as bound while the array still reads it, so only a draw tells the two apart. The first point is at the left end, and the second at the right.
    array.setAttribute(0, 0, 1, GL_FLOAT, 0);
    float x = 0.75f;
    check(
        "a vertex buffer",
        [&x] {
            x = -x;
            return Buffer("vertices", sizeof(x), &x);
        },
        [&array](const Buffer& vertices) { array.setVertexBuffer(0, vertices.span(), sizeof(float)); },
        [&array](GLuint) {
            glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            array.drawArrays(GL_POINTS, 0, 1);
            uint8_t rgba[16] = {};
            glReadPixels(0, 0, 4, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
            return rgba[0] == 0 && rgba[12] == 255;
        }
    );
    if (!everyReused) Vkm::Test::skip(NOT_REUSED);
}

TEST("a bind reaches OpenGL only when it changes something") {
    Vkm::OpenGLTest::requireDefaultFramebuffer(4, 4);
    const auto check = [](
        const char* what,
        GLenum binding,
        const auto& one,
        const auto& other,
        const auto& bind,
        const auto& bindName
    ) {
        std::printf("  %s\n", what);
        bind(one);
        CHECK(boundOf(binding) == one.id());
        bind(other);
        CHECK(boundOf(binding) == other.id());

        // Bound without the library's knowledge, so its own repeated bind makes no GL call.
        bind(one);
        bindName(other.id());
        bind(one);
        CHECK(boundOf(binding) == other.id());
        // From here on, the library again remembers what is bound.
        bind(other);
    };

    const Shader point(pointFolder("point"));
    const Shader otherPoint(pointFolder("other"));
    const auto use = [](const Shader& program) { program.bind(); };
    check("a program", GL_CURRENT_PROGRAM, point, otherPoint, use, glUseProgram);

    const Texture texture("texture", SMALL);
    const Texture otherTexture("other", SMALL);
    const auto bindTexture = [](const Texture& bound) { bound.bindSlot(3); };
    const auto nameTexture = [](GLuint name) { glBindTextureUnit(3, name); };
    glActiveTexture(GL_TEXTURE3);
    check("a texture", GL_TEXTURE_BINDING_2D, texture, otherTexture, bindTexture, nameTexture);

    VertexArray array("array");
    const VertexArray otherArray("other");
    const auto draw = [](const VertexArray& drawn) { drawn.drawArrays(GL_POINTS, 0, 0); };
    check("a vertex array", GL_VERTEX_ARRAY_BINDING, array, otherArray, draw, glBindVertexArray);

    const uint32_t index = 0;
    const Buffer indices("indices", sizeof(index), &index);
    array.setIndexBuffer(indices);
    // It has no instances, so each draw of it draws nothing.
    const DrawElementsIndirectCommand none;
    const Buffer commands("commands", sizeof(none), &none);
    const Buffer otherCommands("other", sizeof(none), &none);
    const auto drawAll      = [&array](const Buffer& list) { array.multiDrawElementsIndirect(GL_POINTS, list.span()); };
    const auto nameCommands = [](GLuint name) { glBindBuffer(GL_DRAW_INDIRECT_BUFFER, name); };
    check("commands", GL_DRAW_INDIRECT_BUFFER_BINDING, commands, otherCommands, drawAll, nameCommands);

    FrameBuffer target("target");
    const FrameBuffer window;
    const auto bindTarget = [](const FrameBuffer& bound) { bound.bind(); };
    const auto nameTarget = [](GLuint name) { glBindFramebuffer(GL_FRAMEBUFFER, name); };
    check("a framebuffer to draw into", GL_DRAW_FRAMEBUFFER_BINDING, target, window, bindTarget, nameTarget);
    check("a framebuffer to read from", GL_READ_FRAMEBUFFER_BINDING, target, window, bindTarget, nameTarget);

    // Each of these feeds changes the buffer, the offset or the stride alone.
    const Buffer vertices("vertices", 64);
    const Buffer otherVertices("other", 64);
    const auto feed = [&array](GLenum part) {
        GLint value = 0;
        glGetVertexArrayIndexediv(array.id(), 0, part, &value);
        return static_cast<GLuint>(value);
    };
    array.setVertexBuffer(0, vertices.span(), 16);
    array.setVertexBuffer(0, otherVertices.span(), 16);
    CHECK(feed(GL_VERTEX_BINDING_BUFFER) == otherVertices.id());
    array.setVertexBuffer(0, otherVertices.span(16, 48), 16);
    GLint64 offset = 0;
    glGetVertexArrayIndexed64iv(array.id(), 0, GL_VERTEX_BINDING_OFFSET, &offset);
    CHECK(offset == 16);
    array.setVertexBuffer(0, otherVertices.span(16, 48), 32);
    CHECK(feed(GL_VERTEX_BINDING_STRIDE) == 32u);
    glVertexArrayVertexBuffer(array.id(), 0, 0, 0, 16);
    array.setVertexBuffer(0, otherVertices.span(16, 48), 32);
    CHECK(feed(GL_VERTEX_BINDING_BUFFER) == 0u);

    target.bind();
    const GLenum two[2]     = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    const GLenum swapped[2] = {GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT0};
    target.setDrawBuffers(two, 2);
    CHECK(boundOf(GL_DRAW_BUFFER0) == GL_COLOR_ATTACHMENT0);
    CHECK(boundOf(GL_DRAW_BUFFER1) == GL_COLOR_ATTACHMENT1);
    target.setDrawBuffers(swapped, 2);
    CHECK(boundOf(GL_DRAW_BUFFER0) == GL_COLOR_ATTACHMENT1);
    CHECK(boundOf(GL_DRAW_BUFFER1) == GL_COLOR_ATTACHMENT0);
    target.setDrawBuffer(GL_COLOR_ATTACHMENT1);
    CHECK(boundOf(GL_DRAW_BUFFER0) == GL_COLOR_ATTACHMENT1);
    CHECK(boundOf(GL_DRAW_BUFFER1) == GL_NONE);
    target.setReadBuffer(GL_NONE);
    CHECK(boundOf(GL_READ_BUFFER) == GL_NONE);
    glNamedFramebufferDrawBuffer(target.id(), GL_NONE);
    glNamedFramebufferReadBuffer(target.id(), GL_COLOR_ATTACHMENT0);
    target.setDrawBuffer(GL_COLOR_ATTACHMENT1);
    target.setReadBuffer(GL_NONE);
    CHECK(boundOf(GL_DRAW_BUFFER0) == GL_NONE);
    CHECK(boundOf(GL_READ_BUFFER) == GL_COLOR_ATTACHMENT0);
    window.bind();
}

TEST("a repeated bind of a texture is skipped only on the units that the library remembers") {
    Vkm::OpenGLTest::requireContext();
    const Texture texture("texture", SMALL);
    // Binds the texture, unbinds it without the library's knowledge, and binds it again. Returns whether the second bind reached GL.
    const auto reaches = [&texture](uint32_t unit) {
        texture.bindSlot(unit);
        glBindTextureUnit(unit, 0);
        texture.bindSlot(unit);
        glActiveTexture(GL_TEXTURE0 + unit);
        return boundOf(GL_TEXTURE_BINDING_2D) == texture.id();
    };
    CHECK(!reaches(State::REMEMBERED_UNITS - 1));
    const GLuint units = boundOf(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS);
    if (units > State::REMEMBERED_UNITS) {
        CHECK(reaches(State::REMEMBERED_UNITS));
        CHECK(reaches(units - 1));
    }
}

TEST("a repeated vertex buffer is skipped only on the bindings that a vertex array remembers") {
    Vkm::OpenGLTest::requireContext();
    const Buffer vertices("vertices", 64);
    VertexArray  array("array");
    // Feeds the binding, takes the feed away without the library's knowledge, and feeds it again. Returns whether the second feed reached GL.
    const auto reaches = [&vertices, &array](uint32_t binding) {
        array.setVertexBuffer(binding, vertices.span(), 16);
        glVertexArrayVertexBuffer(array.id(), binding, 0, 0, 16);
        array.setVertexBuffer(binding, vertices.span(), 16);
        GLint fed = 0;
        glGetVertexArrayIndexediv(array.id(), binding, GL_VERTEX_BINDING_BUFFER, &fed);
        return static_cast<GLuint>(fed) == vertices.id();
    };
    CHECK(!reaches(VertexArray::REMEMBERED_FEEDS - 1));
    const GLuint bindings = boundOf(GL_MAX_VERTEX_ATTRIB_BINDINGS);
    if (bindings > VertexArray::REMEMBERED_FEEDS) {
        CHECK(reaches(VertexArray::REMEMBERED_FEEDS));
        CHECK(reaches(bindings - 1));
    }
}

TEST("deleting a texture detaches it, and it alone, from every framebuffer that holds it") {
    Vkm::OpenGLTest::requireContext();
    FrameBuffer bound("bound");
    FrameBuffer held("held");
    const Texture kept("kept", {GL_TEXTURE_2D, GL_DEPTH_COMPONENT32F, 4, 4});
    std::optional<Texture> color(std::in_place, "color", SMALL);
    std::optional<Texture> layers(
        std::in_place,
        "layers",
        TextureShape{GL_TEXTURE_2D_ARRAY, GL_RGBA8, 4, 4, 2}
    );
    bound.attach(GL_COLOR_ATTACHMENT0, *color);
    held.attach(GL_COLOR_ATTACHMENT0, *color);
    held.attachLayer(GL_COLOR_ATTACHMENT1, *layers, 0, 1);
    held.attach(GL_DEPTH_ATTACHMENT, kept);
    // Another texture takes the place of the first one here.
    const Texture after("after", SMALL);
    held.attach(GL_COLOR_ATTACHMENT2, *color);
    held.attach(GL_COLOR_ATTACHMENT2, after);
    bound.bind();

    color.reset();
    layers.reset();
    CHECK(attachedTo(bound, GL_COLOR_ATTACHMENT0) == 0u);
    CHECK(attachedTo(held, GL_COLOR_ATTACHMENT0) == 0u);
    CHECK(attachedTo(held, GL_COLOR_ATTACHMENT1) == 0u);
    CHECK(attachedTo(held, GL_COLOR_ATTACHMENT2) == after.id());
    CHECK(attachedTo(held, GL_DEPTH_ATTACHMENT) == kept.id());
    FrameBuffer().bind();
}

TEST("a depth-stencil texture takes two points of a framebuffer, and each can be replaced alone") {
    Vkm::OpenGLTest::requireContext();
    constexpr TextureShape DEPTH_STENCIL = {GL_TEXTURE_2D, GL_DEPTH24_STENCIL8, 4, 4};
    FrameBuffer depthFirst("depth first");
    FrameBuffer bothFirst("both first");
    std::optional<Texture> replaced(std::in_place, "replaced", DEPTH_STENCIL);
    std::optional<Texture> shared(std::in_place, "shared", DEPTH_STENCIL);
    const Texture kept("kept", DEPTH_STENCIL);
    depthFirst.attach(GL_DEPTH_ATTACHMENT, *replaced);
    depthFirst.attach(GL_DEPTH_STENCIL_ATTACHMENT, kept);
    bothFirst.attach(GL_DEPTH_STENCIL_ATTACHMENT, *shared);
    bothFirst.attach(GL_DEPTH_ATTACHMENT, kept);

    replaced.reset();
    shared.reset();
    CHECK(attachedTo(depthFirst, GL_DEPTH_ATTACHMENT) == kept.id());
    CHECK(attachedTo(depthFirst, GL_STENCIL_ATTACHMENT) == kept.id());
    CHECK(attachedTo(bothFirst, GL_DEPTH_ATTACHMENT) == kept.id());
    CHECK(attachedTo(bothFirst, GL_STENCIL_ATTACHMENT) == 0u);
}

TEST("load() refuses a context made with KHR_no_error and says why") {
    Vkm::OpenGLTest::requireNoErrorContext();
    const Loaded loaded = load(eglGetProcAddress);
    CHECK(!loaded.ok);
    CHECK(loaded.reason == "the context is made with KHR_no_error, which reports no error: "
        "this library leaves to GL's errors what its headers do not rule out");
}

TEST("bindRange() refuses an offset that some driver would refuse, and binds at one that every driver takes") {
    Vkm::OpenGLTest::requireChildContext();
    const auto bind = [](GLenum target, GLenum start) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            const Buffer buffer("buffer", 2 * MOST_OFFSET_ALIGNMENT);
            const auto startsAt = [start] {
                GLint64 offset = 0;
                glGetInteger64i_v(start, 0, &offset);
                return offset;
            };
            bindRange(target, 0, buffer.span(MOST_OFFSET_ALIGNMENT, 16));
            CHECK(startsAt() == GLint64{MOST_OFFSET_ALIGNMENT});
            bindRange(target, 0, buffer.span(MOST_OFFSET_ALIGNMENT / 2, 16));
            CHECK(startsAt() == GLint64{MOST_OFFSET_ALIGNMENT});
            CHECK(glGetError() == GL_NO_ERROR);
        });
    };
    CHECK(bind(GL_SHADER_STORAGE_BUFFER, GL_SHADER_STORAGE_BUFFER_START) == REFUSED);
    CHECK(bind(GL_UNIFORM_BUFFER, GL_UNIFORM_BUFFER_START) == REFUSED);
    CHECK(Vkm::Test::countInLog("a range bound from offset 128, not a multiple of 256") == 2);
}

TEST("a deleted framebuffer is forgotten, even when a new one gets its name") {
    Vkm::OpenGLTest::requireContext();
    const Texture kept("kept", SMALL);
    std::optional<Texture> earlier(std::in_place, "earlier", SMALL);
    GLuint deleted = 0;
    {
        FrameBuffer first("first");
        first.attach(GL_COLOR_ATTACHMENT0, *earlier);
        deleted = first.id();
    }
    FrameBuffer second("second");
    if (second.id() != deleted) Vkm::Test::skip(NOT_REUSED);
    // An attach through the library would replace what it remembers of the first framebuffer.
    glNamedFramebufferTexture(second.id(), GL_COLOR_ATTACHMENT0, kept.id(), 0);
    earlier.reset();
    CHECK(attachedTo(second, GL_COLOR_ATTACHMENT0) == kept.id());
}
