// What a readback buffer copies off the GPU: a buffer, a texture's layer, or a framebuffer, the window's of a context that has one.

#include <cstddef>
#include <cstdint>
#include <numeric>
#include <string>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/buffer/readback_buffer.h"
#include "vkm_opengl/core/context.h"
#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/shader/compute_shader.h"
#include "vkm_opengl/target/frame_buffer.h"
#include "vkm_opengl/texture/texture.h"

#include "gpu/context.h"
#include "gpu/late.h"
#include "refused.h"
#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

using namespace Vkm::OpenGL;
using Vkm::OpenGLTest::REFUSED;

namespace {

constexpr int      SIDE  = 4;
constexpr uint32_t BYTES = SIDE * SIDE * 4;

int pixelsOf(const ReadbackBuffer& readback, uint8_t red, uint8_t green, uint8_t blue) {
    const auto* pixel = static_cast<const uint8_t*>(readback.data());
    int matching = 0;
    for (size_t i = 0; i < BYTES; i += 4) {
        const bool same = pixel[i] == red && pixel[i + 1] == green && pixel[i + 2] == blue;
        if (same && pixel[i + 3] == 255) ++matching;
    }
    return matching;
}

void clearWindow(float red, float green, float blue) {
    FrameBuffer().clearColor(0, glm::vec4(red, green, blue, 1.0f));
}

} // namespace

TEST("a framebuffer's capture reads its read buffer, the window's or its own, then binds the framebuffer bound before for reading, and puts back the pack buffer") {
    Vkm::OpenGLTest::requireDefaultFramebuffer(SIDE, SIDE);
    clearWindow(1.0f, 0.0f, 1.0f);

    // Another framebuffer bound and a buffer for packing, as a frame may leave them.
    const FrameBuffer bound("bound");
    bound.bind();
    GLuint pack = 0;
    glCreateBuffers(1, &pack);
    glNamedBufferData(pack, BYTES, nullptr, GL_STREAM_READ);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pack);

    ReadbackBuffer readback("readback", BYTES);
    readback.capture(FrameBuffer(), 0, 0, SIDE, SIDE, GL_RGBA, GL_UNSIGNED_BYTE);
    GLint reading = 0;
    GLint packing = 0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &reading);
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &packing);
    CHECK(static_cast<GLuint>(reading) == bound.id());
    CHECK(static_cast<GLuint>(packing) == pack);

    glFinish();
    REQUIRE(readback.arrived());
    CHECK(pixelsOf(readback, 255, 0, 255) == SIDE * SIDE);

    const Texture green("green", {GL_TEXTURE_2D, GL_RGBA8, SIDE, SIDE});
    FrameBuffer drawn("drawn");
    drawn.attach(GL_COLOR_ATTACHMENT0, green);
    drawn.clearColor(0, glm::vec4(0.0f, 1.0f, 0.0f, 1.0f));
    readback.capture(drawn, 0, 0, SIDE, SIDE, GL_RGBA, GL_UNSIGNED_BYTE);
    glFinish();
    REQUIRE(readback.arrived());
    CHECK(pixelsOf(readback, 0, 255, 0) == SIDE * SIDE);
}

TEST("capture copies a buffer's first size() bytes, and arrives once") {
    Vkm::OpenGLTest::requireContext();
    std::vector<uint8_t> bytes(32);
    std::iota(bytes.begin(), bytes.end(), uint8_t{1});
    const Buffer source("source", static_cast<uint32_t>(bytes.size()), bytes.data());

    ReadbackBuffer readback("readback", 16);
    readback.capture(source);
    REQUIRE(readback.pending());
    glFinish();
    REQUIRE(readback.arrived());
    CHECK(!readback.pending());
    CHECK(!readback.arrived());
    const auto* copied = static_cast<const uint8_t*>(readback.data());
    const std::vector<uint8_t> first(bytes.begin(), bytes.begin() + 16);
    CHECK(std::vector<uint8_t>(copied, copied + 16) == first);
}

TEST("a texture's capture copies one layer of one level, rows tight, and puts back the pack buffer bound") {
    Vkm::OpenGLTest::requireContext();
    // Three faces of a cube, the middle one read: three RGB texels a row, nine bytes, none of them padding.
    Texture cube("cube", {GL_TEXTURE_CUBE_MAP, GL_RGB8, 3, 3, 1, 2});
    std::vector<uint8_t> faces(9 * 3 * 6);
    std::iota(faces.begin(), faces.end(), uint8_t{0});
    cube.upload(0, GL_RGB, GL_UNSIGNED_BYTE, faces.data());

    GLuint pack = 0;
    glCreateBuffers(1, &pack);
    glNamedBufferData(pack, 16, nullptr, GL_STREAM_READ);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pack);

    ReadbackBuffer readback("readback", 27);
    readback.capture(cube, 0, 1, GL_RGB, GL_UNSIGNED_BYTE);
    GLint packing = 0;
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &packing);
    CHECK(static_cast<GLuint>(packing) == pack);
    readback.wait();
    const auto* copied = static_cast<const uint8_t*>(readback.data());
    CHECK(
        std::vector<uint8_t>(copied, copied + 27) == std::vector<uint8_t>(
            faces.begin() + 27,
            faces.begin() + 54
        )
    );
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glDeleteBuffers(1, &pack);
}

TEST("a texture's capture past the buffer, its levels or its layers stops the program with the library's asserts on, and with them off each is logged and nothing is captured") {
    const auto capture = [](uint32_t bytes, uint32_t level, uint32_t layer) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            const Texture layers("layers", {GL_TEXTURE_2D_ARRAY, GL_RGBA8, 2, 2, 2, 2});
            ReadbackBuffer readback("readback", bytes);
            readback.capture(layers, level, layer, GL_RGBA, GL_UNSIGNED_BYTE);
            CHECK(readback.pending() == (bytes >= 16 && level < 2 && layer < 2));
            CHECK(glGetError() == GL_NO_ERROR);
        });
    };
    Vkm::OpenGLTest::requireChildContext();
    REQUIRE(capture(16, 0, 1) == Vkm::Test::Ended::Returned);
    CHECK(capture(15, 0, 1) == REFUSED);
    CHECK(capture(16, 2, 0) == REFUSED);
    CHECK(capture(16, 0, 2) == REFUSED);
    CHECK(Vkm::Test::countInLog("does not fit") == 1);
    CHECK(Vkm::Test::countInLog("level 2 of a texture with 2 levels") == 1);
    CHECK(Vkm::Test::countInLog("layer 2 of a level with 2 layers") == 1);
}

TEST("wait returns once the capture in flight has landed, and none is in flight after") {
    Vkm::OpenGLTest::requireContext();
    // Green written once late() ends, so its capture has not landed when wait() is called.
    const auto folder = Vkm::Test::scratch() / "late";
    const std::string writes = "layout(local_size_x = 4, local_size_y = 4) in;\n"
                               "layout(rgba8, binding = 0) writeonly uniform image2D target;\n";
    const std::string body   = "void main() { imageStore(target, ivec2(gl_LocalInvocationID.xy) + int(late()), "
                               "vec4(0.0, 1.0, 0.0, 1.0)); }\n";
    Vkm::Test::writeText(folder / "compute.shader", writes + Vkm::OpenGLTest::LATE + body);
    ComputeShader writer(folder.string());
    writer.setUniform1i("spins", Vkm::OpenGLTest::SPINS);
    writer.setUniform1i("mask", 0);
    const Texture target("target", {GL_TEXTURE_2D, GL_RGBA8, SIDE, SIDE});
    target.bindImage(0, GL_WRITE_ONLY);
    writer.dispatch(1);
    memoryBarrier(GL_TEXTURE_UPDATE_BARRIER_BIT);

    ReadbackBuffer readback("readback", BYTES);
    readback.capture(target, 0, 0, GL_RGBA, GL_UNSIGNED_BYTE);
    REQUIRE(readback.pending());
    readback.wait();
    CHECK(!readback.pending());
    CHECK(pixelsOf(readback, 0, 255, 0) == SIDE * SIDE);
}

TEST("with no capture in flight none arrives, and a capture dropped is no longer in flight and never arrives") {
    Vkm::OpenGLTest::requireContext();
    const Buffer source("source", BYTES);
    ReadbackBuffer readback("readback", BYTES);
    CHECK(!readback.arrived());
    readback.capture(source);
    REQUIRE(readback.pending());
    readback.drop();
    CHECK(!readback.pending());
    glFinish();
    CHECK(!readback.arrived());
}

TEST("a readback buffer moved from holds nothing") {
    Vkm::OpenGLTest::requireContext();
    ReadbackBuffer from("from", BYTES);
    ReadbackBuffer to(std::move(from));
    CHECK(from.size() == 0u);
    CHECK(from.data() == nullptr);
    CHECK(to.size() == BYTES);

    ReadbackBuffer assigned("assigned", 16);
    assigned = std::move(to);
    CHECK(to.size() == 0u);
    CHECK(assigned.size() == BYTES);
}

TEST("a capture empty or past the buffer's size, rows tight, stops the program with the library's asserts on, and with them off each is logged and nothing is captured") {
    const auto capture = [](uint32_t bytes, uint32_t width, GLenum format, uint32_t height = 2) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireDefaultFramebuffer(SIDE, SIDE);
            ReadbackBuffer readback("readback", bytes);
            readback.capture(FrameBuffer(), 0, 0, width, height, format, GL_UNSIGNED_BYTE);
            const size_t taken = (format == GL_RGBA ? 4 : 3) * width * height;
            CHECK(readback.pending() == (taken > 0 && taken <= bytes));
            CHECK(glGetError() == GL_NO_ERROR);
        });
    };
    Vkm::OpenGLTest::requireChildContext([] { Vkm::OpenGLTest::requireDefaultFramebuffer(SIDE, SIDE); });
    REQUIRE(capture(SIDE * 2 * 4, SIDE, GL_RGBA) == Vkm::Test::Ended::Returned);
    CHECK(capture(SIDE * 2 * 4 - 1, SIDE, GL_RGBA) == REFUSED);

    // Three RGB pixels a row: each row takes nine bytes, none of them padding.
    CHECK(capture(18, 3, GL_RGB) == Vkm::Test::Ended::Returned);
    CHECK(capture(17, 3, GL_RGB) == REFUSED);
    CHECK(capture(18, 0, GL_RGB) == REFUSED);
    CHECK(capture(18, 3, GL_RGB, 0) == REFUSED);
    CHECK(Vkm::Test::countInLog("capture is empty or does not fit") == 4);
}

TEST("a capture from a smaller buffer, or of a buffer, a texture or a framebuffer into a readback buffer holding none, stops the program with the library's asserts on, saying why, and with them off each is logged and nothing is captured") {
    enum class From { Buffer, Texture, FrameBuffer };
    const auto capture = [](From what, uint32_t from, uint32_t into) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireDefaultFramebuffer(SIDE, SIDE);
            const Buffer source("source", from);
            // Of a type the size check knows not, as nothing a 0 byte buffer holds then fails it.
            const Texture texture("texture", {GL_TEXTURE_2D, GL_RGB565, SIDE, SIDE});
            ReadbackBuffer readback = into > 0 ? ReadbackBuffer("readback", into) : ReadbackBuffer();
            const GLenum packed     = GL_UNSIGNED_SHORT_5_6_5;
            switch (what) {
                case From::Buffer:      readback.capture(source); break;
                case From::Texture:     readback.capture(texture, 0, 0, GL_RGB, packed); break;
                case From::FrameBuffer: readback.capture(FrameBuffer(), 0, 0, 1, 1, GL_RGB, packed); break;
            }
            CHECK(readback.pending() == (into > 0 && from >= into));
            CHECK(glGetError() == GL_NO_ERROR);
        });
    };
    Vkm::OpenGLTest::requireChildContext([] { Vkm::OpenGLTest::requireDefaultFramebuffer(SIDE, SIDE); });
    REQUIRE(capture(From::Buffer, BYTES, BYTES) == Vkm::Test::Ended::Returned);
    CHECK(capture(From::Buffer, BYTES - 1, BYTES) == REFUSED);
    CHECK(capture(From::Buffer, BYTES, 0) == REFUSED);
    CHECK(capture(From::Texture, BYTES, 0) == REFUSED);
    CHECK(capture(From::FrameBuffer, BYTES, 0) == REFUSED);
    CHECK(Vkm::Test::countInLog("64 bytes at 0 overrun a 63 byte buffer") == 1);
    CHECK(Vkm::Test::countInLog("a readback buffer holding none captures nothing") == 3);
}

TEST("a readback buffer made with no context current stops the program with the library's asserts on, and with them off it is logged, throws nothing and holds none") {
    Vkm::OpenGLTest::requireChildContext();
    const Vkm::Test::Ended ended = Vkm::Test::inChild([] {
        Vkm::OpenGLTest::requireContext();
        Vkm::OpenGLTest::dropContext();
        const ReadbackBuffer readback("readback", BYTES);
        CHECK(readback.size() == 0u);
    });
    CHECK(ended == REFUSED);
    CHECK(Vkm::Test::countInLog("a GL object handed no name") == 1);
}

TEST("a wait or a check with no context current says it failed, and the fence is let go") {
    Vkm::OpenGLTest::requireDefaultFramebuffer(SIDE, SIDE);
    ReadbackBuffer waited("waited", BYTES);
    ReadbackBuffer checked("checked", BYTES);
    waited.capture(FrameBuffer(), 0, 0, SIDE, SIDE, GL_RGBA, GL_UNSIGNED_BYTE);
    checked.capture(FrameBuffer(), 0, 0, SIDE, SIDE, GL_RGBA, GL_UNSIGNED_BYTE);
    Vkm::OpenGLTest::dropContext();

    waited.wait();
    CHECK(!waited.pending());
    CHECK(!checked.arrived());
    CHECK(!checked.pending());
    CHECK(Vkm::Test::countInLog("may not have finished") == 2);
}
