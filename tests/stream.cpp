// A stream ring on a stand-in driver, whose GPU is always as far behind as the ring lets it be.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <utility>
#include <vector>

#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/buffer/stream_ring.h"
#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/load.h"

#include "refused.h"
#include "stand_in.h"
#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

namespace {

using Vkm::OpenGL::Buffer;
using Vkm::OpenGL::BufferSpan;
using Vkm::OpenGL::DeviceStream;
using Vkm::OpenGL::GLFunction;
using Vkm::OpenGL::StreamRing;
using Vkm::OpenGL::grownTo;
using Vkm::OpenGLTest::REFUSED;
using Vkm::OpenGLTest::standIn;

std::map<GLuint, std::vector<uint8_t>> g_buffers;     ///< Those that exist, by name.
GLuint                                 g_named  = 0;  ///< How many names were handed out.
uintptr_t                              g_fenced = 0;  ///< How many fences were placed. Each sync object is its fence's number, from 1.
uintptr_t                              g_passed = 0;  ///< The newest fence that the GPU has passed, which it does only when the CPU waits for it.

void GLAPIENTRY createBuffers(GLsizei count, GLuint* names) {
    for (GLsizei i = 0; i < count; ++i) {
        names[i] = ++g_named;
        g_buffers[names[i]] = {};
    }
}
void GLAPIENTRY deleteBuffers(GLsizei count, const GLuint* names) {
    for (GLsizei i = 0; i < count; ++i) g_buffers.erase(names[i]);
}
void GLAPIENTRY bufferStorage(GLuint name, GLsizeiptr bytes, const void*, GLbitfield) {
    g_buffers.at(name).resize(static_cast<size_t>(bytes));
}
void* GLAPIENTRY mapBufferRange(GLuint name, GLintptr offset, GLsizeiptr, GLbitfield) {
    return g_buffers.at(name).data() + offset;
}
GLboolean GLAPIENTRY unmapBuffer(GLuint) {
    return GL_TRUE;
}
void GLAPIENTRY copyBuffer(GLuint, GLuint, GLintptr, GLintptr, GLsizeiptr) {}
void GLAPIENTRY objectLabel(GLenum, GLuint, GLsizei, const GLchar*) {}
GLsync GLAPIENTRY fenceSync(GLenum, GLbitfield) {
    return reinterpret_cast<GLsync>(++g_fenced);
}
GLenum GLAPIENTRY clientWaitSync(GLsync sync, GLbitfield, GLuint64) {
    g_passed = std::max(g_passed, reinterpret_cast<uintptr_t>(sync));
    return GL_CONDITION_SATISFIED;
}
void GLAPIENTRY deleteSync(GLsync) {}

GLFunction streamLookup(const char* name) {
    if (std::strcmp(name, "glCreateBuffers") == 0)          return standIn(createBuffers);
    if (std::strcmp(name, "glDeleteBuffers") == 0)          return standIn(deleteBuffers);
    if (std::strcmp(name, "glNamedBufferStorage") == 0)     return standIn(bufferStorage);
    if (std::strcmp(name, "glMapNamedBufferRange") == 0)    return standIn(mapBufferRange);
    if (std::strcmp(name, "glUnmapNamedBuffer") == 0)       return standIn(unmapBuffer);
    if (std::strcmp(name, "glCopyNamedBufferSubData") == 0) return standIn(copyBuffer);
    if (std::strcmp(name, "glObjectLabel") == 0)            return standIn(objectLabel);
    if (std::strcmp(name, "glFenceSync") == 0)              return standIn(fenceSync);
    if (std::strcmp(name, "glClientWaitSync") == 0)         return standIn(clientWaitSync);
    if (std::strcmp(name, "glDeleteSync") == 0)             return standIn(deleteSync);
    return Vkm::OpenGLTest::standInLookup(name);
}

constexpr uint32_t REGION = Vkm::OpenGL::MOST_OFFSET_ALIGNMENT;  ///< What a region of a test's ring holds: one write that long ends where the next can begin.

const std::vector<uint8_t> BYTES(4 * REGION, 1);

} // namespace

TEST("a ring refuses a write from null or one larger than a region can be") {
    const auto write = [](const uint8_t* data, uint32_t bytes) {
        return Vkm::Test::inChild([=] {
            REQUIRE(Vkm::OpenGL::load(streamLookup).ok);
            StreamRing    ring;
            const uint8_t byte = 1;
            REQUIRE(ring.write(&byte, 1));
            CHECK(!ring.write(data, bytes));
        });
    };
    const uint8_t byte = 1;
    // Adding the bytes to the next span's start would wrap. None of them is read.
    CHECK(write(&byte, 0xFFFFFFF0u) == REFUSED);
    CHECK(write(&byte, StreamRing::MOST_REGION_BYTES + 1) == REFUSED);
    CHECK(write(nullptr, 1) == REFUSED);
    CHECK(Vkm::Test::countInLog("4294967280 bytes written to a stream") == 1);
    CHECK(Vkm::Test::countInLog("1073741825 bytes written to a stream") == 1);
    CHECK(Vkm::Test::countInLog("a stream given no bytes to write") == 1);
}

TEST("a ring refuses a region size that it cannot have and sizes itself") {
    const auto make = [](uint32_t regionBytes) {
        return Vkm::Test::inChild([=] {
            REQUIRE(Vkm::OpenGL::load(streamLookup).ok);
            StreamRing made(regionBytes);
            CHECK(!made.fits(1));
            const uint8_t byte = 1;
            CHECK(made.write(&byte, 1));
        });
    };
    const auto keeps = [](uint32_t regionBytes) {
        return Vkm::Test::inChild([=] {
            const StreamRing ring(regionBytes);
            CHECK(ring.fits(regionBytes));
            CHECK(!ring.fits(regionBytes + 1));
        });
    };
    CHECK(keeps(1) == Vkm::Test::Ended::Returned);
    CHECK(keeps(StreamRing::MOST_REGION_BYTES) == Vkm::Test::Ended::Returned);
    CHECK(make(0) == REFUSED);
    CHECK(make(StreamRing::MOST_REGION_BYTES + 1) == REFUSED);
    CHECK(Vkm::Test::countInLog("a stream made with a region of 0 bytes") == 1);
    CHECK(Vkm::Test::countInLog("a stream made with a region of 1073741825 bytes") == 1);
}

TEST("the end of a frame waits only for the frame whose memory comes next, whatever each frame did") {
    REQUIRE(Vkm::OpenGL::load(streamLookup).ok);
    constexpr uint32_t FRAMES = 2 * StreamRing::FRAMES_IN_FLIGHT + 2;
    constexpr uint32_t KINDS  = 3;  // A frame does nothing, writes, or retires a buffer.
    struct Written {
        BufferSpan span;
        uintptr_t  fence = 0;  ///< The one that its frame's end places.
    };
    struct Retired {
        GLuint   buffer = 0;
        uint32_t frame  = 0;
    };
    uint32_t sequences = 1;
    for (uint32_t frame = 0; frame < FRAMES; ++frame) sequences *= KINDS;

    // Every sequence of that many frames, read off the digits of its number in base KINDS.
    for (uint32_t sequence = 0; sequence < sequences; ++sequence) {
        g_fenced = 0;
        g_passed = 0;
        StreamRing ring(REGION);
        std::vector<Written>   written;
        std::vector<Retired>   retired;
        std::vector<uintptr_t> fencedAt;  // How many fences were placed by the end of each frame.
        uint32_t digits = sequence;
        for (uint32_t frame = 0; frame < FRAMES; ++frame, digits /= KINDS) {
            const bool writes  = digits % KINDS == 1;
            const bool retires = digits % KINDS == 2;
            if (writes) {
                const BufferSpan span = ring.write(BYTES.data(), REGION);
                const auto readStill = [&](const Written& earlier) {
                    const BufferSpan& at = earlier.span;
                    return earlier.fence > g_passed && at.buffer == span.buffer && at.offset == span.offset;
                };
                REQUIRE(std::none_of(written.begin(), written.end(), readStill));
                written.push_back({span, g_fenced + 1});
            }
            if (retires) {
                Buffer buffer("retired", 16);
                retired.push_back({buffer.id(), frame});
                ring.retire(std::move(buffer));
            }
            ring.endFrame();
            fencedAt.push_back(g_fenced);

            const uintptr_t before = frame == 0 ? 0 : fencedAt[frame - 1];
            REQUIRE(g_fenced == before + (writes || retires ? 1 : 0));
            const bool      full = frame >= StreamRing::FRAMES_IN_FLIGHT;
            const uintptr_t done = full ? fencedAt[frame - StreamRing::FRAMES_IN_FLIGHT] : 0;
            REQUIRE(g_passed == done);
            for (const Retired& one : retired) {
                const bool kept = frame < one.frame + StreamRing::FRAMES_IN_FLIGHT;
                REQUIRE((g_buffers.count(one.buffer) == 1) == kept);
            }
        }
    }
}

TEST("a ring given more room moves a region a frame to a buffer that large, and deletes each old one once no frame reads it") {
    REQUIRE(Vkm::OpenGL::load(streamLookup).ok);
    StreamRing ring(REGION);
    std::vector<GLuint> before;
    for (uint32_t frame = 0; frame < StreamRing::FRAMES_IN_FLIGHT; ++frame) {
        before.push_back(ring.write(BYTES.data(), REGION).buffer);
        ring.endFrame();
    }
    REQUIRE(ring.sized());

    ring.reserve(4 * REGION);
    CHECK(ring.fits(4 * REGION));
    CHECK(!ring.sized());
    for (uint32_t frame = 0; frame < StreamRing::FRAMES_IN_FLIGHT; ++frame) {
        // A write that its old buffer had room for moves the region all the same.
        const GLuint named    = g_named;
        const BufferSpan span = ring.write(BYTES.data(), REGION);
        CHECK(g_named == named + 1);
        CHECK(span.buffer == g_named);
        CHECK(g_buffers.at(span.buffer).size() == 4 * REGION);
        CHECK(ring.sized() == (frame + 1 == StreamRing::FRAMES_IN_FLIGHT));
        // The region's old buffer goes at once: opening it waited for the last frame that read it.
        CHECK(g_buffers.count(before[frame]) == 0);
        ring.endFrame();
    }
    for (uint32_t frame = 0; frame < StreamRing::FRAMES_IN_FLIGHT; ++frame) {
        const GLuint named = g_named;
        ring.write(BYTES.data(), 4 * REGION);
        CHECK(g_named == named);
        ring.endFrame();
    }

    // Less room than the regions have changes nothing.
    ring.reserve(REGION);
    CHECK(ring.sized());
    CHECK(ring.fits(4 * REGION));
}

TEST("a ring with roomFor() its writes makes no buffer for them, and one with a byte less makes one") {
    REQUIRE(Vkm::OpenGL::load(streamLookup).ok);
    // Of one byte each, so that every gap is as long as it can be.
    constexpr uint32_t WRITES = 5;
    const auto buffersFor = [](uint32_t room) {
        StreamRing ring(room);
        ring.write(BYTES.data(), 1);
        const GLuint before = g_named;
        for (uint32_t written = 1; written < WRITES; ++written) ring.write(BYTES.data(), 1);
        return g_named - before;
    };
    const auto room = static_cast<uint32_t>(StreamRing::roomFor(WRITES, WRITES));
    CHECK(buffersFor(room) == 0u);
    CHECK(buffersFor(room - 1) == 1u);
    CHECK(StreamRing::roomFor(REGION, 1) == REGION);
    CHECK(StreamRing::roomFor(0, 0) == 0u);
}

TEST("nothing past 4 GiB fits a ring, though it may have room for the low 32 bits of the length") {
    REQUIRE(Vkm::OpenGL::load(streamLookup).ok);
    StreamRing ring(2 * REGION);
    ring.write(BYTES.data(), REGION);
    REQUIRE(ring.fits(REGION));
    constexpr uint64_t PAST = uint64_t{1} << 32;
    for (const uint64_t bytes : {PAST, PAST + REGION, UINT64_MAX}) CHECK(!ring.fits(bytes));
}

TEST("a ring refuses to reserve more room than a region can have") {
    const auto reserve = [](uint32_t bytes) {
        return Vkm::Test::inChild([=] {
            REQUIRE(Vkm::OpenGL::load(streamLookup).ok);
            StreamRing ring(REGION);
            ring.reserve(bytes);
            CHECK(ring.fits(bytes) == (bytes <= StreamRing::MOST_REGION_BYTES));
            CHECK(ring.fits(REGION));
        });
    };
    CHECK(reserve(StreamRing::MOST_REGION_BYTES) == Vkm::Test::Ended::Returned);
    CHECK(reserve(StreamRing::MOST_REGION_BYTES + 1) == REFUSED);
    CHECK(Vkm::Test::countInLog("1073741825 bytes reserved in a stream") == 1);
}
