// The per-frame stream on a real context.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <utility>
#include <vector>

#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/buffer/fence.h"
#include "vkm_opengl/buffer/stream_ring.h"
#include "vkm_opengl/core/context.h"
#include "vkm_opengl/core/gl.h"

#include "gpu/context.h"
#include "gpu/late.h"
#include "vkm_test/check.h"

using namespace Vkm::OpenGL;
using Vkm::OpenGLTest::LateDraw;
using Vkm::OpenGLTest::untilLate;

namespace {

LateDraw lateReader() {
    return LateDraw(
        "layout(std430, binding = 0) readonly buffer Source { uint source[]; };\n"
        "layout(std430, binding = 1) writeonly buffer Target { uint target[]; };\n",
        "target[0] = source[late()];"
    );
}

std::vector<uint8_t> bytesFrom(uint8_t first, uint32_t count) {
    std::vector<uint8_t> bytes(count);
    for (uint32_t i = 0; i < count; ++i) bytes[i] = static_cast<uint8_t>(first + i);
    return bytes;
}

constexpr uint32_t SMALL_WRITES = 16 * MOST_OFFSET_ALIGNMENT;  ///< Room in a region for a few small writes.

GLint64 sizeOf(GLuint buffer) {
    GLint64 bytes = 0;
    glGetNamedBufferParameteri64v(buffer, GL_BUFFER_SIZE, &bytes);
    return bytes;
}

std::vector<uint8_t> held(const BufferSpan& span) {
    std::vector<uint8_t> bytes(span.bytes);
    glGetNamedBufferSubData(span.buffer, span.offset, span.bytes, bytes.data());
    return bytes;
}

} // namespace

TEST("a ring keeps each write whole, at an offset that any shader block can bind") {
    Vkm::OpenGLTest::requireContext();
    GLint storage = 0;
    GLint uniform = 0;
    glGetIntegerv(GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT, &storage);
    glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &uniform);

    StreamRing ring(SMALL_WRITES);
    const std::vector<uint8_t> a = bytesFrom(1, 100);
    const std::vector<uint8_t> b = bytesFrom(7, 36);
    const BufferSpan first  = ring.write(a.data(), static_cast<uint32_t>(a.size()));
    const BufferSpan second = ring.write(b.data(), static_cast<uint32_t>(b.size()));
    CHECK(second.offset >= first.offset + first.bytes);
    CHECK(second.offset % MOST_OFFSET_ALIGNMENT == 0u);
    // This driver asks for no more than that.
    CHECK(MOST_OFFSET_ALIGNMENT % static_cast<uint32_t>(storage) == 0u);
    CHECK(MOST_OFFSET_ALIGNMENT % static_cast<uint32_t>(uniform) == 0u);
    CHECK(held(first) == a);
    CHECK(held(second) == b);
    CHECK(!ring.write(a.data(), 0));

    // The next frame writes into a region of its own.
    ring.endFrame();
    const BufferSpan next = ring.write(b.data(), static_cast<uint32_t>(b.size()));
    CHECK(next.buffer != first.buffer);
    CHECK(held(first) == a);
    CHECK(held(next) == b);

    // Given more room, each region moves to a larger buffer when its turn comes.
    const std::vector<uint8_t> large = bytesFrom(1, 4 * SMALL_WRITES);
    ring.reserve(4 * SMALL_WRITES);
    for (uint32_t frame = 0; frame < 2 * StreamRing::FRAMES_IN_FLIGHT; ++frame) {
        ring.endFrame();
        const BufferSpan span = ring.write(large.data(), 4 * SMALL_WRITES);
        CHECK(sizeOf(span.buffer) == GLint64{4 * SMALL_WRITES});
        CHECK(held(span) == large);
    }
}

TEST("a buffer given up is deleted only once no frame in flight can read it") {
    Vkm::OpenGLTest::requireContext();
    StreamRing   ring;
    DeviceStream device("device");
    const std::vector<uint8_t> small = bytesFrom(3, 64);
    const BufferSpan before = ring.write(small.data(), static_cast<uint32_t>(small.size()));
    const auto region = static_cast<uint32_t>(sizeOf(before.buffer));

    const std::vector<uint8_t> large = bytesFrom(5, 3 * region);
    const BufferSpan grown = ring.write(large.data(), static_cast<uint32_t>(large.size()));
    REQUIRE(grown.buffer != before.buffer);
    CHECK(held(grown) == large);
    CHECK(held(before) == small);

    const GLuint shorter = device.upload(ring, small.data(), 64).buffer;
    REQUIRE(device.upload(ring, large.data(), 1000).buffer != shorter);
    Buffer handed("handed", 16);
    const GLuint handedOver = handed.id();
    ring.retire(std::move(handed));
    CHECK(handed.id() == 0u);

    struct GivenUp {
        const char* by;
        GLuint      buffer;
    };
    const GivenUp buffers[] = {
        {"a ring whose region grew", before.buffer},
        {"a device stream that grew", shorter},
        {"its owner, with retire()", handedOver},
    };
    for (uint32_t frame = 0; frame < StreamRing::FRAMES_IN_FLIGHT; ++frame) {
        ring.endFrame();
        for (const GivenUp& given : buffers) {
            std::printf("  frame %u, %s\n", frame, given.by);
            CHECK(glIsBuffer(given.buffer) == GL_TRUE);
        }
        ring.write(small.data(), 1);
    }
    for (const GivenUp& given : buffers) {
        std::printf("  at last, %s\n", given.by);
        CHECK(glIsBuffer(given.buffer) == GL_FALSE);
    }
}

TEST("fits() answers yes exactly when the next write stays in the same buffer") {
    Vkm::OpenGLTest::requireContext();
    const uint32_t alignment = MOST_OFFSET_ALIGNMENT;
    const std::vector<uint8_t> bytes = bytesFrom(1, 8 * alignment);
    // One region is a multiple of the alignment, and the other ends three bytes past one.
    for (const uint32_t regionBytes : {4 * alignment, 4 * alignment + 3}) {
        const StreamRing fresh(regionBytes);
        CHECK(fresh.fits(regionBytes));
        CHECK(!fresh.fits(regionBytes + 1));
        for (uint32_t lead = 1; lead <= 3 * alignment; ++lead) {
            const uint32_t start = (lead + alignment - 1) / alignment * alignment;
            const uint32_t room  = regionBytes - start;
            for (const uint32_t more : {room, room + 1}) {
                StreamRing ring(regionBytes);
                const GLuint buffer   = ring.write(bytes.data(), lead).buffer;
                const bool fitted     = ring.fits(more);
                const BufferSpan span = ring.write(bytes.data(), more);
                CHECK(fitted == (more == room));
                CHECK(fitted == (span.buffer == buffer));
                CHECK(held(span) == std::vector<uint8_t>(bytes.begin(), bytes.begin() + more));
            }
        }
    }
}

TEST("a ring never overwrites data that the GPU may still read") {
    LateDraw reader = lateReader();
    for (const bool between : {true, false}) {
        untilLate([&](int steps) {
            const uint32_t none   = 0;
            const uint32_t first  = 0x11111111u;
            const uint32_t second = 0x22222222u;
            const Buffer target("target", sizeof(none), &none);
            StreamRing ring;
            const BufferSpan read = ring.write(&first, sizeof(first));
            bindRange(GL_SHADER_STORAGE_BUFFER, 0, read);
            bindRange(GL_SHADER_STORAGE_BUFFER, 1, target.span());
            reader.run(steps);
            Fence done;
            done.place();
            ring.endFrame();

            for (uint32_t frame = 1; frame < StreamRing::FRAMES_IN_FLIGHT; ++frame) {
                if (between) ring.write(&second, sizeof(second));
                ring.endFrame();
            }
            if (done.passed()) return false;
            const BufferSpan again = ring.write(&second, sizeof(second));
            REQUIRE(again.buffer == read.buffer);
            REQUIRE(again.offset == read.offset);

            memoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
            uint32_t got = 0;
            target.read(0, sizeof(got), &got);
            CHECK(got == first);
            return true;
        });
    }
}

TEST("a device stream holds what was uploaded and patched, through each change of its length and its room") {
    Vkm::OpenGLTest::requireContext();
    StreamRing   ring;
    DeviceStream device("device");
    device.reserve(ring, 16);
    CHECK(!device.span());

    std::vector<uint8_t> expected = bytesFrom(1, 64);
    const BufferSpan uploaded = device.upload(ring, expected.data(), static_cast<uint32_t>(expected.size()));
    CHECK(uploaded.offset == 0u);
    CHECK(held(uploaded) == expected);

    const std::vector<uint8_t> patch = bytesFrom(200, 8);
    device.patch(ring, 16, patch.data(), static_cast<uint32_t>(patch.size()));
    std::copy(patch.begin(), patch.end(), expected.begin() + 16);
    CHECK(held(device.span()) == expected);

    // Room past the buffer's end is a new buffer, and room that the buffer has changes nothing.
    device.reserve(ring, 1000);
    const GLuint roomy = device.span().buffer;
    CHECK(roomy != uploaded.buffer);
    CHECK(held(device.span()) == expected);
    device.reserve(ring, 10);
    device.resize(ring, 1000);
    CHECK(device.span().buffer == roomy);
    CHECK(device.span().bytes == 1000u);
    CHECK(held(BufferSpan{roomy, 0, 64}) == expected);

    // More than the buffer holds.
    device.resize(ring, 4000);
    CHECK(device.span().buffer != roomy);
    CHECK(device.span().bytes == 4000u);
    CHECK(held(BufferSpan{device.span().buffer, 0, 64}) == expected);
    device.resize(ring, 10);
    CHECK(held(device.span()) == std::vector<uint8_t>(expected.begin(), expected.begin() + 10));

    const std::vector<uint8_t> large = bytesFrom(9, 9000);
    CHECK(held(device.upload(ring, large.data(), static_cast<uint32_t>(large.size()))) == large);
    CHECK(!device.upload(ring, large.data(), 0));
    CHECK(!device.span());
}
