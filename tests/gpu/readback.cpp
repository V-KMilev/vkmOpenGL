#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <numeric>
#include <vector>

#include <glm/glm.hpp>

#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/buffer/fence.h"
#include "vkm_opengl/buffer/readback_buffer.h"
#include "vkm_opengl/core/context.h"
#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/target/frame_buffer.h"
#include "vkm_opengl/texture/texture.h"

#include "gpu/context.h"
#include "gpu/late.h"
#include "refused.h"
#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

using namespace Vkm::OpenGL;
using Vkm::OpenGLTest::LateDraw;
using Vkm::OpenGLTest::REFUSED;
using Vkm::OpenGLTest::untilLate;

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

TEST("a capture reads the window, a framebuffer, a texture or a buffer, and restores what was bound") {
    Vkm::OpenGLTest::requireDefaultFramebuffer(SIDE, SIDE);
    clearWindow(1.0f, 0.0f, 1.0f);

    // Bound as a frame may leave them.
    const FrameBuffer bound("bound");
    bound.bind();
    GLuint pack = 0;
    glCreateBuffers(1, &pack);
    glNamedBufferData(pack, BYTES, nullptr, GL_STREAM_READ);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pack);
    const auto checkRestored = [&] {
        GLint reading = 0;
        GLint packing = 0;
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &reading);
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &packing);
        CHECK(static_cast<GLuint>(reading) == bound.id());
        CHECK(static_cast<GLuint>(packing) == pack);
    };

    ReadbackBuffer readback("readback", BYTES);
    CHECK(!readback.arrived());
    readback.capture(FrameBuffer(), 0, 0, SIDE, SIDE, GL_RGBA, GL_UNSIGNED_BYTE);
    checkRestored();
    REQUIRE(readback.pending());
    glFinish();
    REQUIRE(readback.arrived());
    // It arrives once.
    CHECK(!readback.pending());
    CHECK(!readback.arrived());
    CHECK(pixelsOf(readback, 255, 0, 255) == SIDE * SIDE);

    const Texture green("green", {GL_TEXTURE_2D, GL_RGBA8, SIDE, SIDE});
    FrameBuffer drawn("drawn");
    drawn.attach(GL_COLOR_ATTACHMENT0, green);
    drawn.clearColor(0, glm::vec4(0.0f, 1.0f, 0.0f, 1.0f));
    readback.capture(drawn, 0, 0, SIDE, SIDE, GL_RGBA, GL_UNSIGNED_BYTE);
    readback.wait();
    CHECK(pixelsOf(readback, 0, 255, 0) == SIDE * SIDE);

    const auto readBytes = [&readback](size_t count) {
        const auto* read = static_cast<const uint8_t*>(readback.data());
        return std::vector<uint8_t>(read, read + count);
    };
    std::vector<uint8_t> counting(9 * 3 * 6);
    std::iota(counting.begin(), counting.end(), uint8_t{1});
    const Buffer source("source", static_cast<uint32_t>(counting.size()), counting.data());
    readback.capture(source);
    readback.wait();
    CHECK(readBytes(BYTES) == std::vector<uint8_t>(counting.begin(), counting.begin() + BYTES));

    // A row is nine bytes, with no padding. The second face is read.
    Texture cube("cube", {GL_TEXTURE_CUBE_MAP, GL_RGB8, 3, 3});
    cube.upload(0, GL_RGB, GL_UNSIGNED_BYTE, counting.data());
    readback.capture(cube, 0, 1, GL_RGB, GL_UNSIGNED_BYTE);
    checkRestored();
    readback.wait();
    CHECK(readBytes(27) == std::vector<uint8_t>(counting.begin() + 27, counting.begin() + 54));

    readback.capture(source);
    REQUIRE(readback.pending());
    readback.drop();
    CHECK(!readback.pending());
    glFinish();
    CHECK(!readback.arrived());
}

TEST("wait() returns once the capture in flight has arrived") {
    LateDraw draw;
    const std::vector<uint8_t> bytes(BYTES, 7);
    const Buffer source("source", BYTES, bytes.data());
    untilLate([&](int steps) {
        draw.run(steps);
        Fence drawn;
        drawn.place();
        // The draw uses neither buffer, so that no driver waits for it to make the copy.
        ReadbackBuffer readback("readback", BYTES);
        readback.capture(source);
        if (drawn.passed()) return false;
        REQUIRE(readback.pending());
        readback.wait();
        CHECK(drawn.passed());
        CHECK(!readback.pending());
        const auto* read = static_cast<const uint8_t*>(readback.data());
        CHECK(std::vector<uint8_t>(read, read + BYTES) == bytes);
        return true;
    });
}

TEST("a capture refuses a source that is not there, is empty or does not fit into its buffer") {
    using Capture = std::function<void(ReadbackBuffer&)>;
    const auto capture = [](uint32_t bytes, const Capture& make, bool taken) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireDefaultFramebuffer(SIDE, SIDE);
            ReadbackBuffer readback = bytes > 0 ? ReadbackBuffer("readback", bytes) : ReadbackBuffer();
            make(readback);
            CHECK(readback.pending() == taken);
            CHECK(glGetError() == GL_NO_ERROR);
        });
    };
    const auto window = [](uint32_t width, uint32_t height, GLenum format) {
        return [=](ReadbackBuffer& into) {
            into.capture(FrameBuffer(), 0, 0, width, height, format, GL_UNSIGNED_BYTE);
        };
    };
    const auto layer = [](uint32_t level, uint32_t which) {
        return [=](ReadbackBuffer& into) {
            const Texture layers("layers", {GL_TEXTURE_2D_ARRAY, GL_RGBA8, 2, 2, 2, 2});
            into.capture(layers, level, which, GL_RGBA, GL_UNSIGNED_BYTE);
        };
    };
    const auto noTexture = [](ReadbackBuffer& into) {
        into.capture(Texture(), 0, 0, GL_RGBA, GL_UNSIGNED_BYTE);
    };
    const auto buffer = [](ReadbackBuffer& into) { into.capture(Buffer("source", BYTES)); };
    Vkm::OpenGLTest::requireChildContext([] { Vkm::OpenGLTest::requireDefaultFramebuffer(SIDE, SIDE); });
    REQUIRE(capture(32, window(4, 2, GL_RGBA), true) == Vkm::Test::Ended::Returned);
    // A row of three RGB pixels is nine bytes, with no padding.
    REQUIRE(capture(18, window(3, 2, GL_RGB), true) == Vkm::Test::Ended::Returned);
    REQUIRE(capture(16, layer(1, 1), true) == Vkm::Test::Ended::Returned);
    REQUIRE(capture(16, layer(0, 1), true) == Vkm::Test::Ended::Returned);
    REQUIRE(capture(BYTES, buffer, true) == Vkm::Test::Ended::Returned);

    struct Row {
        const char* told;
        uint32_t    bytes;  ///< Of the readback buffer. 0 is one made by default.
        Capture     make;
    };
    const Row rows[] = {
        {"a 4x2 capture is empty or does not fit a 31 byte readback buffer", 31, window(4, 2, GL_RGBA)},
        {"a 3x2 capture is empty or does not fit a 17 byte readback buffer", 17, window(3, 2, GL_RGB)},
        {"a 0x2 capture is empty", 18, window(0, 2, GL_RGB)},
        {"a 3x0 capture is empty", 18, window(3, 0, GL_RGB)},
        {"a 2x2 capture does not fit a 15 byte readback buffer", 15, layer(0, 1)},
        {"level 2 of a texture with 2 levels", 16, layer(2, 0)},
        {"layer 2 of a level with 2 layers", 16, layer(0, 2)},
        {"level 0 of a texture with 0 levels", 16, noTexture},
        {"65 bytes at 0 overrun a 64 byte buffer", BYTES + 1, buffer},
        {"a readback buffer holding none captures nothing", 0, buffer},
        {"a readback buffer holding none captures nothing", 0, layer(0, 1)},
        {"a readback buffer holding none captures nothing", 0, window(4, 2, GL_RGBA)},
    };
    for (const Row& row : rows) {
        std::printf("  %s\n", row.told);
        const int before = Vkm::Test::countInLog(row.told);
        CHECK(capture(row.bytes, row.make, false) == REFUSED);
        CHECK(Vkm::Test::countInLog(row.told) == before + 1);
    }
}
