// The per-frame stream on a real context.

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

#include "vkm_log/assert.h"

#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/buffer/fence.h"
#include "vkm_opengl/buffer/stream_ring.h"
#include "vkm_opengl/core/context.h"
#include "vkm_opengl/core/gl.h"

#include "gpu/context.h"
#include "gpu/late.h"
#include "refused.h"
#include "vkm_test/check.h"

using namespace Vkm::OpenGL;
using Vkm::OpenGLTest::LateDraw;
using Vkm::OpenGLTest::REFUSED;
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
}

TEST("a region that grows deletes its old buffer only once no frame can read it") {
    Vkm::OpenGLTest::requireContext();
    StreamRing ring;
    const std::vector<uint8_t> small = bytesFrom(3, 64);
    const BufferSpan before = ring.write(small.data(), static_cast<uint32_t>(small.size()));
    const auto region = static_cast<uint32_t>(sizeOf(before.buffer));

    const std::vector<uint8_t> large = bytesFrom(5, 3 * region);
    const BufferSpan grown = ring.write(large.data(), static_cast<uint32_t>(large.size()));
    CHECK(grown.buffer != before.buffer);
    CHECK(held(grown) == large);
    CHECK(held(before) == small);

    for (uint32_t frame = 0; frame < StreamRing::FRAMES_IN_FLIGHT; ++frame) {
        ring.endFrame();
        CHECK(glIsBuffer(before.buffer) == GL_TRUE);
        ring.write(small.data(), static_cast<uint32_t>(small.size()));
    }
    ring.endFrame();
    ring.write(small.data(), static_cast<uint32_t>(small.size()));
    CHECK(glIsBuffer(before.buffer) == GL_FALSE);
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

TEST("a ring given more room keeps every write whole as its regions move, a frame each, to buffers that large") {
    Vkm::OpenGLTest::requireContext();
    const std::vector<uint8_t> bytes = bytesFrom(1, 4 * SMALL_WRITES);
    StreamRing ring(SMALL_WRITES);
    for (uint32_t frame = 0; frame < StreamRing::FRAMES_IN_FLIGHT; ++frame) {
        ring.write(bytes.data(), SMALL_WRITES);
        ring.endFrame();
    }
    ring.reserve(4 * SMALL_WRITES);
    for (uint32_t frame = 0; frame < 2 * StreamRing::FRAMES_IN_FLIGHT; ++frame) {
        const BufferSpan span = ring.write(bytes.data(), 4 * SMALL_WRITES);
        CHECK(sizeOf(span.buffer) == GLint64{4 * SMALL_WRITES});
        CHECK(held(span) == bytes);
        CHECK(ring.sized() == (frame + 1 >= StreamRing::FRAMES_IN_FLIGHT));
        ring.endFrame();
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

TEST("a device stream holds exactly what was uploaded last, whatever its length") {
    Vkm::OpenGLTest::requireContext();
    StreamRing   ring;
    DeviceStream device("device");
    CHECK(!device.span());

    const std::vector<uint8_t> small = bytesFrom(1, 64);
    const BufferSpan uploaded = device.upload(ring, small.data(), static_cast<uint32_t>(small.size()));
    CHECK(uploaded.offset == 0u);
    CHECK(uploaded.bytes == 64u);
    CHECK(held(uploaded) == small);

    const std::vector<uint8_t> large = bytesFrom(9, 1000);
    const BufferSpan grown = device.upload(ring, large.data(), static_cast<uint32_t>(large.size()));
    CHECK(device.span().bytes == 1000u);
    CHECK(held(grown) == large);

    CHECK(!device.upload(ring, large.data(), 0));
    CHECK(!device.span());
}

TEST("a device stream keeps its data when it is resized, and a patch changes only its own range") {
    Vkm::OpenGLTest::requireContext();
    StreamRing   ring;
    DeviceStream device("device");
    std::vector<uint8_t> expected = bytesFrom(1, 64);
    device.upload(ring, expected.data(), static_cast<uint32_t>(expected.size()));

    const std::vector<uint8_t> patch = bytesFrom(200, 8);
    device.patch(ring, 16, patch.data(), static_cast<uint32_t>(patch.size()));
    std::copy(patch.begin(), patch.end(), expected.begin() + 16);
    CHECK(held(device.span()) == expected);

    // More than the device buffer holds.
    const GLuint before = device.span().buffer;
    device.resize(ring, 1000);
    CHECK(device.span().buffer != before);
    CHECK(device.span().bytes == 1000u);
    CHECK(held(BufferSpan{device.span().buffer, 0, 64}) == expected);

    device.resize(ring, 10);
    CHECK(held(device.span()) == std::vector<uint8_t>(expected.begin(), expected.begin() + 10));
}

TEST("a device stream with room made ahead keeps its data, its length and its buffer up to that room") {
    Vkm::OpenGLTest::requireContext();
    StreamRing   ring;
    DeviceStream device("device");
    device.reserve(ring, 16);
    CHECK(!device.span());

    std::vector<uint8_t> expected = bytesFrom(1, 64);
    const GLuint small = device.upload(ring, expected.data(), static_cast<uint32_t>(expected.size())).buffer;
    device.reserve(ring, 1000);
    const GLuint roomy = device.span().buffer;
    CHECK(roomy != small);
    CHECK(device.span().bytes == 64u);
    CHECK(held(device.span()) == expected);

    device.reserve(ring, 10);
    device.resize(ring, 1000);
    CHECK(device.span().buffer == roomy);
    CHECK(held(BufferSpan{roomy, 0, 64}) == expected);
}

TEST("a device stream refuses a patch past its length and changes nothing") {
    const auto patch = [](uint32_t offset) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            StreamRing   ring;
            DeviceStream device("device");
            const std::vector<uint8_t> bytes = bytesFrom(1, 8);
            device.upload(ring, bytes.data(), 8);
            // The whole device buffer, which is larger than the stream's 8 bytes.
            GLint size = 0;
            glGetNamedBufferParameteriv(device.span().buffer, GL_BUFFER_SIZE, &size);
            const BufferSpan whole{device.span().buffer, 0, static_cast<uint32_t>(size)};
            const std::vector<uint8_t> before  = held(whole);
            const std::vector<uint8_t> patched = bytesFrom(100, 4);
            device.patch(ring, offset, patched.data(), 4);
            CHECK((held(whole) == before) == (offset > 4));
            CHECK(glGetError() == GL_NO_ERROR);
        });
    };
    Vkm::OpenGLTest::requireChildContext();
    REQUIRE(patch(4) == Vkm::Test::Ended::Returned);
    CHECK(patch(5) == REFUSED);
    // Adding the bytes to the offset wraps to a sum that would fit.
    CHECK(patch(0xFFFFFFFEu) == REFUSED);
    CHECK(Vkm::Test::countInLog("overrun a 8 byte span") == 2);
}

TEST("a retired buffer is deleted once no frame in flight can read it") {
    Vkm::OpenGLTest::requireContext();
    StreamRing ring;
    const uint8_t byte = 1;
    ring.write(&byte, 1);
    Buffer handed("handed", 16);
    const GLuint name = handed.id();
    ring.retire(std::move(handed));
    CHECK(handed.id() == 0u);
    // Deleted at the first write after FRAMES_IN_FLIGHT frames have ended.
    for (uint32_t frame = 0; frame < StreamRing::FRAMES_IN_FLIGHT; ++frame) {
        ring.endFrame();
        CHECK(glIsBuffer(name) == GL_TRUE);
        ring.write(&byte, 1);
    }
    CHECK(glIsBuffer(name) == GL_FALSE);
}

TEST("a device stream that grows keeps its old buffer until no frame in flight can read it") {
    Vkm::OpenGLTest::requireContext();
    StreamRing   ring;
    DeviceStream device("device");
    const std::vector<uint8_t> small = bytesFrom(1, 64);
    const std::vector<uint8_t> large = bytesFrom(9, 1000);
    const GLuint before = device.upload(ring, small.data(), static_cast<uint32_t>(small.size())).buffer;
    device.upload(ring, large.data(), static_cast<uint32_t>(large.size()));
    REQUIRE(device.span().buffer != before);
    CHECK(glIsBuffer(before) == GL_TRUE);
    for (uint32_t frame = 0; frame < StreamRing::FRAMES_IN_FLIGHT; ++frame) {
        ring.endFrame();
        CHECK(glIsBuffer(before) == GL_TRUE);
        ring.write(small.data(), 1);
    }
    CHECK(glIsBuffer(before) == GL_FALSE);
}
