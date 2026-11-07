// The frame's stream on a real context: where its spans land, when a buffer it outgrew or was handed goes, and what a device stream copies.

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "vkm_log/assert.h"

#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/buffer/stream_ring.h"
#include "vkm_opengl/core/context.h"
#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/shader/compute_shader.h"

#include "gpu/context.h"
#include "gpu/late.h"
#include "refused.h"
#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

using namespace Vkm::OpenGL;
using Vkm::OpenGLTest::REFUSED;

namespace {

/// Copies the first word of its source into its target once late() ends, at the index late() answers, masked to 0.
const std::string LATE_READER = std::string(R"(layout(local_size_x = 1) in;
layout(std430, binding = 0) readonly buffer Source { uint source[]; };
layout(std430, binding = 1) writeonly buffer Target { uint target[]; };
)") + Vkm::OpenGLTest::LATE + "void main() { target[0] = source[late()]; }\n";

std::vector<uint8_t> bytesFrom(uint8_t first, uint32_t count) {
    std::vector<uint8_t> bytes(count);
    for (uint32_t i = 0; i < count; ++i) bytes[i] = static_cast<uint8_t>(first + i);
    return bytes;
}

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

TEST("a stream's spans hold what was written, each at an offset any block may bind, a frame's region its own") {
    Vkm::OpenGLTest::requireContext();
    GLint storage = 0;
    GLint uniform = 0;
    glGetIntegerv(GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT, &storage);
    glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &uniform);

    StreamRing ring;
    const std::vector<uint8_t> a = bytesFrom(1, 100);
    const std::vector<uint8_t> b = bytesFrom(7, 36);
    const BufferSpan first  = ring.write(a.data(), static_cast<uint32_t>(a.size()));
    const BufferSpan second = ring.write(b.data(), static_cast<uint32_t>(b.size()));
    CHECK(second.offset >= first.offset + first.bytes);
    for (const BufferSpan& span : {first, second}) {
        CHECK(span.offset % static_cast<uint32_t>(storage) == 0u);
        CHECK(span.offset % static_cast<uint32_t>(uniform) == 0u);
    }
    CHECK(held(first) == a);
    CHECK(held(second) == b);
    CHECK(!ring.write(a.data(), 0));

    // The next frame writes past what this one wrote, in a region of its own.
    ring.endFrame();
    const BufferSpan next = ring.write(b.data(), static_cast<uint32_t>(b.size()));
    CHECK(next.offset > second.offset + second.bytes);
    CHECK(held(first) == a);
    CHECK(held(next) == b);
}

TEST("a stream outgrown moves to a larger buffer, and the old one goes once no frame can read it") {
    Vkm::OpenGLTest::requireContext();
    StreamRing ring;
    const std::vector<uint8_t> small = bytesFrom(3, 64);
    const BufferSpan before = ring.write(small.data(), static_cast<uint32_t>(small.size()));
    const auto region = static_cast<uint32_t>(sizeOf(before.buffer) / StreamRing::FRAMES);
    ring.endFrame();

    // Three times what a region holds, past what doubling gives: a new buffer, its regions at least that large.
    const std::vector<uint8_t> large = bytesFrom(5, 3 * region);
    const BufferSpan grown = ring.write(large.data(), static_cast<uint32_t>(large.size()));
    CHECK(grown.buffer != before.buffer);
    CHECK(held(grown) == large);
    CHECK(glIsBuffer(before.buffer) == GL_TRUE);

    for (uint32_t frame = 0; frame < StreamRing::FRAMES; ++frame) {
        ring.endFrame();
        CHECK(glIsBuffer(before.buffer) == GL_TRUE);
        ring.write(small.data(), static_cast<uint32_t>(small.size()));
    }
    ring.endFrame();
    ring.write(small.data(), static_cast<uint32_t>(small.size()));
    CHECK(glIsBuffer(before.buffer) == GL_FALSE);
}

TEST("a stream's regions double when a frame outgrows them, however little it needs past them") {
    Vkm::OpenGLTest::requireContext();
    StreamRing ring;
    const std::vector<uint8_t> first = bytesFrom(1, 4096);
    const BufferSpan before = ring.write(first.data(), static_cast<uint32_t>(first.size()));
    const uint32_t region = static_cast<uint32_t>(sizeOf(before.buffer) / StreamRing::FRAMES);
    ring.endFrame();

    const std::vector<uint8_t> more = bytesFrom(2, region + 1);
    const BufferSpan grown = ring.write(more.data(), static_cast<uint32_t>(more.size()));
    CHECK(sizeOf(grown.buffer) == 2 * sizeOf(before.buffer));
}

TEST("a stream writes no region the GPU may still read: a region comes round again once the frame that used it is done") {
    Vkm::OpenGLTest::requireContext();
    const auto folder = Vkm::Test::scratch() / "late";
    Vkm::Test::writeText(folder / "compute.shader", LATE_READER);
    ComputeShader reader(folder.string());
    reader.setUniform1i("spins", Vkm::OpenGLTest::SPINS);
    reader.setUniform1i("mask", 0);
    const uint32_t none = 0;
    const Buffer target("target", sizeof(none), &none);

    StreamRing ring;
    const uint32_t first  = 0x11111111u;
    const uint32_t second = 0x22222222u;
    const BufferSpan read = ring.write(&first, sizeof(first));
    bindRange(GL_SHADER_STORAGE_BUFFER, 0, read);
    bindRange(GL_SHADER_STORAGE_BUFFER, 1, target.span());
    reader.dispatch(1);
    ring.endFrame();

    // The frames between, until the region the GPU reads comes round again.
    for (uint32_t frame = 1; frame < StreamRing::FRAMES; ++frame) {
        ring.write(&second, sizeof(second));
        ring.endFrame();
    }
    const BufferSpan again = ring.write(&second, sizeof(second));
    REQUIRE(again.buffer == read.buffer);
    REQUIRE(again.offset == read.offset);

    memoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    uint32_t got = 0;
    target.read(0, sizeof(got), &got);
    CHECK(got == first);
}

TEST("a stream the driver maps no memory for says so and stops, whatever the build") {
    // With no context current, the driver maps nothing; with the library's asserts on, the buffer it makes first stops it.
    const auto writeIn = [](bool current) {
        return Vkm::Test::inChild([current] {
            Vkm::OpenGLTest::requireContext();
            if (!current) Vkm::OpenGLTest::dropContext();
            StreamRing ring;
            const uint8_t byte = 1;
            ring.write(&byte, 1);
        });
    };
    Vkm::OpenGLTest::requireChildContext();
    REQUIRE(writeIn(true) == Vkm::Test::Ended::Returned);
    CHECK(writeIn(false) == Vkm::Test::Ended::Stopped);
    const char* said = Vkm::Log::ASSERTS
        ? "a GL object handed no name"
        : "[FATAL] The driver mapped none of the";
    CHECK(Vkm::Test::countInLog(said) == 1);
}

TEST("a device stream holds what was uploaded from its start, however long, and an upload of nothing empties it") {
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

TEST("a device stream's upload the ring's write refuses, from null or past what a region holds, stops the program with the library's asserts on, and with them off it is logged and the stream holds what it held") {
    const auto upload = [](const uint8_t* data, uint32_t bytes) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            StreamRing   ring;
            DeviceStream device("device");
            const std::vector<uint8_t> small = bytesFrom(1, 64);
            REQUIRE(device.upload(ring, small.data(), static_cast<uint32_t>(small.size())));
            CHECK(!device.upload(ring, data, bytes));
            CHECK(device.span().bytes == 64u);
            CHECK(held(device.span()) == small);
        });
    };
    Vkm::OpenGLTest::requireChildContext();
    const uint8_t byte = 1;
    CHECK(upload(nullptr, 64) == REFUSED);
    CHECK(upload(&byte, StreamRing::MOST_REGION_BYTES + 1) == REFUSED);
    CHECK(Vkm::Test::countInLog("a stream given no bytes to write") == 1);
    CHECK(Vkm::Test::countInLog("1073741825 bytes written to a stream") == 1);
}

TEST("a device stream grows to half again the upload that outgrew it, so one up to that keeps its buffer and one past it moves") {
    Vkm::OpenGLTest::requireContext();
    StreamRing   ring;
    DeviceStream device("device");
    const std::vector<uint8_t> first = bytesFrom(1, 1000);
    const std::vector<uint8_t> more  = bytesFrom(3, 1500);
    const std::vector<uint8_t> past  = bytesFrom(5, 1501);
    const GLuint before = device.upload(ring, first.data(), static_cast<uint32_t>(first.size())).buffer;
    const BufferSpan after = device.upload(ring, more.data(), static_cast<uint32_t>(more.size()));
    CHECK(after.buffer == before);
    CHECK(held(after) == more);

    const BufferSpan moved = device.upload(ring, past.data(), static_cast<uint32_t>(past.size()));
    CHECK(moved.buffer != before);
    CHECK(held(moved) == past);
}

TEST("a device stream resized keeps what it holds up to the shorter length, and a patch changes its own range alone") {
    Vkm::OpenGLTest::requireContext();
    StreamRing   ring;
    DeviceStream device("device");
    std::vector<uint8_t> expected = bytesFrom(1, 64);
    device.upload(ring, expected.data(), static_cast<uint32_t>(expected.size()));

    const std::vector<uint8_t> patch = bytesFrom(200, 8);
    device.patch(ring, 16, patch.data(), static_cast<uint32_t>(patch.size()));
    std::copy(patch.begin(), patch.end(), expected.begin() + 16);
    CHECK(held(device.span()) == expected);

    // Past what its buffer holds: a larger one, holding the same bytes.
    const GLuint before = device.span().buffer;
    device.resize(ring, 1000);
    CHECK(device.span().buffer != before);
    CHECK(device.span().bytes == 1000u);
    CHECK(held(BufferSpan{device.span().buffer, 0, 64}) == expected);

    device.resize(ring, 10);
    CHECK(held(device.span()) == std::vector<uint8_t>(expected.begin(), expected.begin() + 10));
}

TEST("a stream's write or a device stream's patch of no bytes does nothing, from null or past the stream's length: nothing logged, no GL error, the stream holding what it held") {
    Vkm::OpenGLTest::requireContext();
    StreamRing   ring;
    DeviceStream device("device");
    const std::vector<uint8_t> small = bytesFrom(1, 64);
    REQUIRE(device.upload(ring, small.data(), static_cast<uint32_t>(small.size())));
    CHECK(!ring.write(nullptr, 0));
    device.patch(ring, 128, nullptr, 0);
    CHECK(device.span().bytes == 64u);
    CHECK(held(device.span()) == small);
    CHECK(glGetError() == GL_NO_ERROR);
    CHECK(Vkm::Test::logText().empty());
}

TEST("a patch past a device stream's length stops the program with the library's asserts on, saying why, and with them off it is logged and changes nothing") {
    const auto patch = [](uint32_t offset) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            StreamRing   ring;
            DeviceStream device("device");
            const std::vector<uint8_t> bytes = bytesFrom(1, 8);
            device.upload(ring, bytes.data(), 8);
            // The whole buffer, which holds more than the stream's 8 bytes, as one that went on would write past them.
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
    // So far that adding the bytes wraps to a sum that fits.
    CHECK(patch(0xFFFFFFFEu) == REFUSED);
    CHECK(Vkm::Test::countInLog("overrun a 8 byte span") == 2);
}

TEST("a write past what a region holds, or from null, stops at the library's assert, or is logged and writes nothing, and never past the region") {
    const auto write = [](const uint8_t* data, uint32_t bytes) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            StreamRing    ring;
            const uint8_t byte = 1;
            REQUIRE(ring.write(&byte, 1));
            CHECK(!ring.write(data, bytes));
        });
    };
    Vkm::OpenGLTest::requireChildContext();
    const uint8_t byte = 1;
    // Past what a region holds, and so many that adding them to where the next span starts would wrap; none is read.
    CHECK(write(&byte, 0xFFFFFFF0u) == REFUSED);
    CHECK(write(&byte, StreamRing::MOST_REGION_BYTES + 1) == REFUSED);
    CHECK(write(nullptr, 1) == REFUSED);
    CHECK(Vkm::Test::countInLog("4294967280 bytes written to a stream") == 1);
    CHECK(Vkm::Test::countInLog("1073741825 bytes written to a stream") == 1);
    CHECK(Vkm::Test::countInLog("a stream given no bytes to write") == 1);
}

TEST("a buffer handed to the ring goes once no frame that could read it is in flight") {
    Vkm::OpenGLTest::requireContext();
    StreamRing ring;
    const uint8_t byte = 1;
    ring.write(&byte, 1);
    Buffer handed("handed", 16);
    const GLuint name = handed.id();
    ring.retire(std::move(handed));
    CHECK(handed.id() == 0u);
    // Handed over in the open frame: it goes at the first write once FRAMES frames have ended.
    for (uint32_t frame = 0; frame < StreamRing::FRAMES; ++frame) {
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
    for (uint32_t frame = 0; frame < StreamRing::FRAMES; ++frame) {
        ring.endFrame();
        CHECK(glIsBuffer(before) == GL_TRUE);
        ring.write(small.data(), 1);
    }
    CHECK(glIsBuffer(before) == GL_FALSE);
}
