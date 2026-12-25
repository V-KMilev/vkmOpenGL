// What the library remembers of bindings and names, read back from GL.

#include <EGL/egl.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/buffer/fence.h"
#include "vkm_opengl/buffer/readback_buffer.h"
#include "vkm_opengl/buffer/stream_ring.h"
#include "vkm_opengl/buffer/timer_ring.h"
#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/load.h"
#include "vkm_opengl/detail/state.h"
#include "vkm_opengl/shader/compute_shader.h"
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

void requireReused(GLuint deleted, GLuint made) {
    if (made != deleted) Vkm::Test::skip("the driver did not hand the deleted name out again");
}

std::string computeFolder(const std::string& name) {
    const auto folder = Vkm::Test::scratch() / name;
    Vkm::Test::writeText(folder / "compute.shader", "layout(local_size_x = 1) in;\nvoid main() {}\n");
    return folder.string();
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

constexpr TextureShape SMALL = {GL_TEXTURE_2D, GL_RGBA8, 4, 4};  ///< With no mip chain.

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

TEST("a new texture with a deleted one's name is bound to the unit that the old one held") {
    Vkm::OpenGLTest::requireContext();
    GLuint deleted = 0;
    {
        const Texture first("first", SMALL);
        first.bindSlot(3);
        deleted = first.id();
    }
    const Texture second("second", SMALL);
    requireReused(deleted, second.id());
    second.bindSlot(3);
    glActiveTexture(GL_TEXTURE3);
    CHECK(boundOf(GL_TEXTURE_BINDING_2D) == second.id());
}

TEST("binding an empty texture clears the unit, even after the last texture there was deleted") {
    Vkm::OpenGLTest::requireContext();
    const Texture flat("flat", SMALL);
    flat.bindSlot(6);
    {
        const Texture cube("cube", {GL_TEXTURE_CUBE_MAP, GL_RGBA8, 4, 4});
        cube.bindSlot(6);
    }
    Texture{}.bindSlot(6);
    glActiveTexture(GL_TEXTURE6);
    CHECK(boundOf(GL_TEXTURE_BINDING_2D) == 0u);
}

TEST("a new vertex array with a deleted one's name is bound") {
    Vkm::OpenGLTest::requireDefaultFramebuffer(4, 4);
    const Shader point(pointFolder("point"));
    point.bind();
    GLuint deleted = 0;
    {
        const VertexArray first("first");
        first.drawArrays(GL_POINTS, 0, 1);
        deleted = first.id();
    }
    const VertexArray second("second");
    requireReused(deleted, second.id());
    second.drawArrays(GL_POINTS, 0, 1);
    CHECK(boundOf(GL_VERTEX_ARRAY_BINDING) == second.id());
}

TEST("a new buffer with a deleted one's name feeds a vertex array in its place") {
    Vkm::OpenGLTest::requireDefaultFramebuffer(4, 1);
    glViewport(0, 0, 4, 1);
    const Shader placed(placedFolder("placed"));
    placed.bind();
    VertexArray array("array");
    array.setAttribute(0, 0, 1, GL_FLOAT, 0);

    // GL reports a deleted buffer's name as bound while the array still reads it, so only a draw tells the two apart.
    const float left  = -0.75f;
    const float right = 0.75f;
    GLuint deleted    = 0;
    {
        const Buffer first("first", sizeof(left), &left);
        array.setVertexBuffer(0, first.span(), sizeof(float));
        deleted = first.id();
    }
    const Buffer second("second", sizeof(right), &right);
    requireReused(deleted, second.id());
    array.setVertexBuffer(0, second.span(), sizeof(float));
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    array.drawArrays(GL_POINTS, 0, 1);
    uint8_t rgba[16] = {};
    glReadPixels(0, 0, 4, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    CHECK(rgba[0] == 0);
    CHECK(rgba[12] == 255);
}

TEST("a new buffer of commands with a deleted one's name is bound") {
    Vkm::OpenGLTest::requireDefaultFramebuffer(4, 4);
    const Shader point(pointFolder("point"));
    point.bind();
    const uint32_t index = 0;
    const Buffer indices("indices", sizeof(index), &index);
    VertexArray array("array");
    array.setIndexBuffer(indices);

    // It has no instances, so each draw of it draws nothing.
    const DrawElementsIndirectCommand none;
    GLuint deleted = 0;
    {
        const Buffer first("first", sizeof(none), &none);
        array.multiDrawElementsIndirect(GL_POINTS, first.span());
        deleted = first.id();
    }
    const Buffer second("second", sizeof(none), &none);
    requireReused(deleted, second.id());
    array.multiDrawElementsIndirect(GL_POINTS, second.span());
    CHECK(boundOf(GL_DRAW_INDIRECT_BUFFER_BINDING) == second.id());
}

TEST("a buffer of commands that is bound already is not bound again") {
    Vkm::OpenGLTest::requireDefaultFramebuffer(4, 4);
    const Shader point(pointFolder("point"));
    point.bind();
    const uint32_t index = 0;
    const Buffer indices("indices", sizeof(index), &index);
    VertexArray array("array");
    array.setIndexBuffer(indices);

    // It has no instances, so each draw of it draws nothing.
    const DrawElementsIndirectCommand none;
    const Buffer drawn("drawn", sizeof(none), &none);
    const Buffer other("other", sizeof(none), &none);
    array.multiDrawElementsIndirect(GL_POINTS, drawn.span());
    CHECK(boundOf(GL_DRAW_INDIRECT_BUFFER_BINDING) == drawn.id());

    // Bound without the library's knowledge, so its own repeated bind makes no GL call.
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, other.id());
    array.multiDrawElementsIndirect(GL_POINTS, drawn.span());
    CHECK(boundOf(GL_DRAW_INDIRECT_BUFFER_BINDING) == other.id());
}

TEST("a texture, a vertex array or a vertex buffer that is bound already is not bound again") {
    Vkm::OpenGLTest::requireDefaultFramebuffer(4, 4);
    const Shader point(pointFolder("point"));
    point.bind();
    const Texture texture("texture", SMALL);
    const Buffer vertices("vertices", 64);
    const VertexArray other("other");
    VertexArray array("array");
    texture.bindSlot(3);
    array.setVertexBuffer(0, vertices.span(), 16);
    array.drawArrays(GL_POINTS, 0, 0);

    // Bound without the library's knowledge, so its own repeated binds make no GL call.
    glBindTextureUnit(3, 0);
    glVertexArrayVertexBuffer(array.id(), 0, 0, 0, 16);
    glBindVertexArray(other.id());
    texture.bindSlot(3);
    array.setVertexBuffer(0, vertices.span(), 16);
    array.drawArrays(GL_POINTS, 0, 0);
    glActiveTexture(GL_TEXTURE3);
    CHECK(boundOf(GL_TEXTURE_BINDING_2D) == 0u);
    CHECK(boundOf(GL_VERTEX_ARRAY_BINDING) == other.id());
    GLint fed = 0;
    glGetVertexArrayIndexediv(array.id(), 0, GL_VERTEX_BINDING_BUFFER, &fed);
    CHECK(fed == 0);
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

TEST("a vertex buffer is set again when only its buffer, its offset or its stride changed") {
    Vkm::OpenGLTest::requireContext();
    const Buffer vertices("vertices", 64);
    const Buffer others("others", 64);
    VertexArray  array("array");
    array.setVertexBuffer(0, vertices.span(), 16);
    array.setVertexBuffer(0, others.span(), 16);
    GLint fed = 0;
    glGetVertexArrayIndexediv(array.id(), 0, GL_VERTEX_BINDING_BUFFER, &fed);
    CHECK(static_cast<GLuint>(fed) == others.id());
    array.setVertexBuffer(0, vertices.span(), 16);
    array.setVertexBuffer(0, vertices.span(16, 48), 16);
    GLint64 offset = 0;
    glGetVertexArrayIndexed64iv(array.id(), 0, GL_VERTEX_BINDING_OFFSET, &offset);
    CHECK(offset == 16);
    array.setVertexBuffer(0, vertices.span(16, 48), 32);
    GLint stride = 0;
    glGetVertexArrayIndexediv(array.id(), 0, GL_VERTEX_BINDING_STRIDE, &stride);
    CHECK(stride == 32);
}

TEST("a framebuffer is bound for drawing and reading, but not again while it stays bound") {
    Vkm::OpenGLTest::requireContext();
    const FrameBuffer target("target");
    const FrameBuffer window;
    target.bind();
    CHECK(boundOf(GL_DRAW_FRAMEBUFFER_BINDING) == target.id());
    CHECK(boundOf(GL_READ_FRAMEBUFFER_BINDING) == target.id());
    window.bind();
    CHECK(boundOf(GL_DRAW_FRAMEBUFFER_BINDING) == 0u);
    target.bind();

    // Bound without the library's knowledge, so its own repeated bind makes no GL call.
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    target.bind();
    CHECK(boundOf(GL_DRAW_FRAMEBUFFER_BINDING) == 0u);
}

TEST("a new framebuffer with a deleted one's name is bound") {
    Vkm::OpenGLTest::requireContext();
    GLuint deleted = 0;
    {
        const FrameBuffer first("first");
        first.bind();
        deleted = first.id();
    }
    const FrameBuffer second("second");
    requireReused(deleted, second.id());
    second.bind();
    CHECK(boundOf(GL_DRAW_FRAMEBUFFER_BINDING) == second.id());
}

TEST("a program is bound when another one is in use, but not again while it stays in use") {
    Vkm::OpenGLTest::requireContext();
    const Shader first(pointFolder("first"));
    const Shader second(pointFolder("second"));
    first.bind();
    CHECK(boundOf(GL_CURRENT_PROGRAM) == first.id());
    second.bind();
    CHECK(boundOf(GL_CURRENT_PROGRAM) == second.id());
    first.bind();
    CHECK(boundOf(GL_CURRENT_PROGRAM) == first.id());

    // Changed without the library's knowledge, so its own repeated bind makes no GL call.
    glUseProgram(0);
    first.bind();
    CHECK(boundOf(GL_CURRENT_PROGRAM) == 0u);
}

TEST("a draw binds the vertex array that it draws from") {
    Vkm::OpenGLTest::requireDefaultFramebuffer(4, 4);
    const Shader point(pointFolder("point"));
    point.bind();

    const VertexArray bound("bound");
    const VertexArray drawn("drawn");
    bound.drawArrays(GL_POINTS, 0, 1);
    drawn.drawArrays(GL_POINTS, 0, 1);
    CHECK(boundOf(GL_VERTEX_ARRAY_BINDING) == drawn.id());
    bound.drawArraysInstanced(GL_POINTS, 0, 1, 1);
    CHECK(boundOf(GL_VERTEX_ARRAY_BINDING) == bound.id());
}

TEST("a dispatch uses its own program, whichever one was bound") {
    Vkm::OpenGLTest::requireContext();
    const Shader used(pointFolder("used"));
    const ComputeShader dispatched(computeFolder("dispatched"));
    used.bind();
    dispatched.dispatch(1);
    CHECK(boundOf(GL_CURRENT_PROGRAM) == dispatched.id());
}

TEST("a framebuffer's draw and read buffers are set only when they change") {
    Vkm::OpenGLTest::requireContext();
    FrameBuffer target("target");
    target.bind();
    const GLenum two[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    target.setDrawBuffers(two, 2);
    CHECK(boundOf(GL_DRAW_BUFFER0) == GL_COLOR_ATTACHMENT0);
    CHECK(boundOf(GL_DRAW_BUFFER1) == GL_COLOR_ATTACHMENT1);
    target.setDrawBuffer(GL_COLOR_ATTACHMENT0);
    CHECK(boundOf(GL_DRAW_BUFFER1) == GL_NONE);
    const GLenum swapped[2] = {GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT0};
    target.setDrawBuffers(two, 2);
    target.setDrawBuffers(swapped, 2);
    CHECK(boundOf(GL_DRAW_BUFFER0) == GL_COLOR_ATTACHMENT1);
    CHECK(boundOf(GL_DRAW_BUFFER1) == GL_COLOR_ATTACHMENT0);
    target.setDrawBuffer(GL_COLOR_ATTACHMENT1);
    CHECK(boundOf(GL_DRAW_BUFFER0) == GL_COLOR_ATTACHMENT1);
    CHECK(boundOf(GL_DRAW_BUFFER1) == GL_NONE);
    target.setReadBuffer(GL_NONE);
    CHECK(boundOf(GL_READ_BUFFER) == GL_NONE);

    // Set without the library's knowledge, so its own repeated sets make no GL call.
    glNamedFramebufferDrawBuffer(target.id(), GL_NONE);
    glNamedFramebufferReadBuffer(target.id(), GL_COLOR_ATTACHMENT0);
    target.setDrawBuffer(GL_COLOR_ATTACHMENT1);
    target.setReadBuffer(GL_NONE);
    CHECK(boundOf(GL_DRAW_BUFFER0) == GL_NONE);
    CHECK(boundOf(GL_READ_BUFFER) == GL_COLOR_ATTACHMENT0);
    FrameBuffer().bind();
}

TEST("a repeated list of draw buffers is skipped unless it is longer than a framebuffer remembers") {
    Vkm::OpenGLTest::requireContext();
    FrameBuffer target("target");
    target.bind();
    // Sets the list, cuts it to none without the library's knowledge, and sets it again. Returns whether the second set reached GL.
    const auto reaches = [&target](uint32_t count) {
        std::vector<GLenum> list(count);
        for (uint32_t at = 0; at < count; ++at) list[at] = GL_COLOR_ATTACHMENT0 + at;
        target.setDrawBuffers(list.data(), count);
        glNamedFramebufferDrawBuffer(target.id(), GL_NONE);
        target.setDrawBuffers(list.data(), count);
        return boundOf(GL_DRAW_BUFFER0) == GL_COLOR_ATTACHMENT0;
    };
    CHECK(!reaches(FrameBuffer::REMEMBERED_DRAW_BUFFERS));
    const GLuint longest = std::min(boundOf(GL_MAX_DRAW_BUFFERS), boundOf(GL_MAX_COLOR_ATTACHMENTS));
    if (longest > FrameBuffer::REMEMBERED_DRAW_BUFFERS) CHECK(reaches(longest));
    FrameBuffer().bind();
}

TEST("deleting a texture detaches it from every framebuffer that holds it") {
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
    bound.bind();

    color.reset();
    layers.reset();
    CHECK(attachedTo(bound, GL_COLOR_ATTACHMENT0) == 0u);
    CHECK(attachedTo(held, GL_COLOR_ATTACHMENT0) == 0u);
    CHECK(attachedTo(held, GL_COLOR_ATTACHMENT1) == 0u);
    CHECK(attachedTo(held, GL_DEPTH_ATTACHMENT) == kept.id());
    FrameBuffer().bind();
}

TEST("deleting a texture that another one replaced in a framebuffer detaches nothing") {
    Vkm::OpenGLTest::requireContext();
    FrameBuffer framebuffer("framebuffer");
    std::optional<Texture> first(std::in_place, "first", SMALL);
    const Texture second("second", SMALL);
    framebuffer.attach(GL_COLOR_ATTACHMENT0, *first);
    framebuffer.attach(GL_COLOR_ATTACHMENT0, second);
    first.reset();
    CHECK(attachedTo(framebuffer, GL_COLOR_ATTACHMENT0) == second.id());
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

TEST("load() refuses a new context while an object of the old one still exists") {
    Vkm::OpenGLTest::requireContext();
    const auto refusedWhile = [](const auto& make) {
        const auto held = make();
        const Loaded loaded = load(eglGetProcAddress);
        const std::string why = "names of the context loaded last are held yet";
        return !loaded.ok && loaded.reason.find(why) != std::string::npos;
    };
    CHECK(refusedWhile([] { return std::make_unique<Buffer>("buffer", 16u); }));
    CHECK(refusedWhile([] {
        auto fence = std::make_unique<Fence>();
        fence->place();
        return fence;
    }));
    CHECK(refusedWhile([] {
        auto ring = std::make_unique<StreamRing>();
        const uint8_t byte = 1;
        ring->write(&byte, 1);
        return ring;
    }));
    CHECK(refusedWhile([] { return std::make_unique<ReadbackBuffer>("readback", 16u); }));
    CHECK(refusedWhile([] { return std::make_unique<TimerRing>(1u); }));
    CHECK(refusedWhile([] { return std::make_unique<ComputeShader>(computeFolder("held")); }));

    // A refused load leaves what the library remembers as it was. The texture is unbound without the library's knowledge, so its own repeated bind makes no GL call.
    {
        const Texture texture("texture", SMALL);
        texture.bindSlot(3);
        glBindTextureUnit(3, 0);
        CHECK(!load(eglGetProcAddress).ok);
        texture.bindSlot(3);
        glActiveTexture(GL_TEXTURE3);
        CHECK(boundOf(GL_TEXTURE_BINDING_2D) == 0u);
    }
    CHECK(load(eglGetProcAddress).ok);
}

TEST("load() unbinds what was bound in the context before") {
    Vkm::OpenGLTest::requireContext();
    // Made and bound without the library's knowledge.
    GLuint array       = 0;
    GLuint framebuffer = 0;
    GLuint buffer      = 0;
    glCreateVertexArrays(1, &array);
    glCreateFramebuffers(1, &framebuffer);
    glCreateBuffers(1, &buffer);
    const char* source = "#version 450 core\nlayout(local_size_x = 1) in;\nvoid main() {}\n";
    glUseProgram(glCreateShaderProgramv(GL_COMPUTE_SHADER, 1, &source));
    glBindVertexArray(array);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, buffer);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, buffer);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 8);
    REQUIRE(glGetError() == GL_NO_ERROR);

    REQUIRE(load(eglGetProcAddress).ok);
    CHECK(boundOf(GL_CURRENT_PROGRAM) == 0u);
    CHECK(boundOf(GL_VERTEX_ARRAY_BINDING) == 0u);
    CHECK(boundOf(GL_DRAW_FRAMEBUFFER_BINDING) == 0u);
    CHECK(boundOf(GL_READ_FRAMEBUFFER_BINDING) == 0u);
    CHECK(boundOf(GL_DRAW_INDIRECT_BUFFER_BINDING) == 0u);
    CHECK(boundOf(GL_PIXEL_UNPACK_BUFFER_BINDING) == 0u);
    CHECK(boundOf(GL_UNPACK_ROW_LENGTH) == 0u);
}

TEST("the first bind to a texture unit after load() reaches OpenGL, whatever the context held there") {
    Vkm::OpenGLTest::requireContext();
    // Made and bound without the library's knowledge.
    GLuint texture = 0;
    glCreateTextures(GL_TEXTURE_2D, 1, &texture);
    glBindTextureUnit(6, texture);
    REQUIRE(glGetError() == GL_NO_ERROR);

    REQUIRE(load(eglGetProcAddress).ok);
    Texture{}.bindSlot(6);
    glActiveTexture(GL_TEXTURE6);
    CHECK(boundOf(GL_TEXTURE_BINDING_2D) == 0u);
}

TEST("load() refuses a context made with KHR_no_error and says why") {
    Vkm::OpenGLTest::requireNoErrorContext();
    const Loaded loaded = load(eglGetProcAddress);
    CHECK(!loaded.ok);
    CHECK(loaded.reason == "the context is made with KHR_no_error, which reports no error: "
        "this library leaves to GL's errors what its headers do not rule out");
}

TEST("bindRange() refuses any target but a storage or a uniform buffer") {
    Vkm::OpenGLTest::requireChildContext();
    const Vkm::Test::Ended ended = Vkm::Test::inChild([] {
        Vkm::OpenGLTest::requireContext();
        const Buffer buffer("buffer", 16);
        bindRange(GL_ARRAY_BUFFER, 0, buffer.span());
        CHECK(boundOf(GL_ARRAY_BUFFER_BINDING) == 0u);
        CHECK(glGetError() == GL_NO_ERROR);
    });
    CHECK(ended == REFUSED);
    const Vkm::Test::Ended counters = Vkm::Test::inChild([] {
        Vkm::OpenGLTest::requireContext();
        const Buffer buffer("buffer", 16);
        bindRange(GL_ATOMIC_COUNTER_BUFFER, 0, buffer.span());
        GLint bound = -1;
        glGetIntegeri_v(GL_ATOMIC_COUNTER_BUFFER_BINDING, 0, &bound);
        CHECK(bound == 0);
        CHECK(glGetError() == GL_NO_ERROR);
    });
    CHECK(counters == REFUSED);
    CHECK(Vkm::Test::countInLog("a range bound at 0x8892, not a storage or a uniform buffer") == 1);
    CHECK(Vkm::Test::countInLog("a range bound at 0x92c0, not a storage or a uniform buffer") == 1);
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
    requireReused(deleted, second.id());
    // An attach through the library would replace what it remembers of the first framebuffer.
    glNamedFramebufferTexture(second.id(), GL_COLOR_ATTACHMENT0, kept.id(), 0);
    earlier.reset();
    CHECK(attachedTo(second, GL_COLOR_ATTACHMENT0) == kept.id());
}
