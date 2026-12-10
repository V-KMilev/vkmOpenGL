#define VKM_LOG_CATEGORY "BUFFER"

#include "vkm_opengl/buffer/stream_ring.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <limits>
#include <utility>

#include "vkm_log/assert.h"
#include "vkm_log/logger.h"

#include "vkm_opengl/detail/error_handle.h"
#include "vkm_opengl/detail/range.h"

namespace Vkm::OpenGL {

namespace {

constexpr GLbitfield MAPPING = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;

constexpr uint32_t INITIAL_REGION_BYTES = 1u << 20;  ///< What a region holds until a frame outgrows it.

uint32_t alignUp(uint32_t bytes, uint32_t alignment) {
    // The alignment is a power of two, as spanAlignment() makes it.
    return (bytes + alignment - 1) & ~(alignment - 1);
}

uint32_t spanAlignment() {
    // At least any scalar's alignment, so each datum a vertex fetch, an indirect command or a pixel transfer reads starts at a multiple of its size, as GL asks.
    constexpr GLint least = alignof(std::max_align_t);
    GLint storage = least;
    GLint uniform = least;
    VKM_OPENGL_CHECK(glGetIntegerv(GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT, &storage));
    VKM_OPENGL_CHECK(glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &uniform));
    uint32_t alignment = least;
    while (alignment < static_cast<uint32_t>(std::max(storage, uniform))) alignment <<= 1;
    return alignment;
}

} // namespace

StreamRing::StreamRing()
    : m_regionBytes(INITIAL_REGION_BYTES) {}

StreamRing::~StreamRing() {
    unmap();
}

void StreamRing::unmap() noexcept {
    if (m_mapped != nullptr) VKM_OPENGL_CHECK(glUnmapNamedBuffer(m_buffer.id()));
    m_mapped = nullptr;
}

BufferSpan StreamRing::write(const void* data, uint32_t bytes) {
    if (bytes == 0) return {};
    if (!VKM_GUARD(data != nullptr, "a stream given no bytes to write")) return {};
    const bool held = VKM_GUARD(
        bytes <= MOST_REGION_BYTES,
        "%u bytes written to a stream, past the %u a region holds",
        bytes,
        MOST_REGION_BYTES
    );
    if (!held) return {};
    if (!m_open) open();

    uint32_t start = alignUp(m_cursor, m_alignment);
    if (m_mapped == nullptr || !fits(start, bytes, m_regionBytes)) {
        grow(bytes);
        start = 0;
    }
    const uint32_t offset = m_region * m_regionBytes + start;
    std::memcpy(m_mapped + offset, data, bytes);
    m_cursor = start + bytes;
    return BufferSpan{m_buffer.id(), offset, bytes};
}

void StreamRing::endFrame() {
    if (!m_open) return;
    m_fences[m_region].place();
    m_open = false;
    ++m_frame;
}

void StreamRing::retire(Buffer buffer) {
    if (buffer.id() != 0) m_retired.push_back(Retired{std::move(buffer), m_frame});
}

void StreamRing::open() {
    m_region = (m_region + 1) % FRAMES;
    m_fences[m_region].wait();
    // The frame that last read a retired buffer is now done when FRAMES frames have ended since.
    const auto done = [this](const Retired& retired) { return retired.frame + FRAMES <= m_frame; };
    m_retired.erase(std::remove_if(m_retired.begin(), m_retired.end(), done), m_retired.end());

    m_cursor = 0;
    m_open   = true;
}

void StreamRing::grow(uint32_t bytes) {
    if (m_buffer.id() == 0) {
        m_alignment = spanAlignment();
    } else {
        // Earlier spans this frame still read the old buffer.
        unmap();
        retire(std::move(m_buffer));
        m_regionBytes *= 2;
    }
    m_regionBytes = std::min(alignUp(std::max(m_regionBytes, bytes), m_alignment), MOST_REGION_BYTES);

    const auto size = static_cast<GLsizeiptr>(m_regionBytes) * FRAMES;
    m_buffer = Buffer("stream ring", static_cast<uint32_t>(size), nullptr, MAPPING);
    void* mapped = nullptr;
    VKM_OPENGL_CHECK(mapped = glMapNamedBufferRange(m_buffer.id(), 0, size, MAPPING));
    m_mapped = static_cast<uint8_t*>(mapped);
    m_cursor = 0;
    // A frame's data then has nowhere to go: no later write can be kept, as one in a frame cannot throw.
    if (m_mapped == nullptr) {
        LOG_FATAL("The driver mapped none of the %u bytes the frame's stream needs", m_regionBytes * FRAMES);
        Vkm::Log::stopProgram();
    }
}

DeviceStream::DeviceStream(std::string label)
    : m_label(std::move(label)) {}

BufferSpan DeviceStream::upload(StreamRing& ring, const void* data, uint32_t bytes) {
    if (bytes == 0) {
        m_bytes = 0;
        return {};
    }
    const BufferSpan staged = ring.write(data, bytes);
    if (!staged) return {};
    // Replaced whole: a buffer grown for it copies nothing of what it held.
    m_bytes = 0;
    resize(ring, bytes);
    m_buffer.copyFrom(staged);
    return span();
}

void DeviceStream::resize(StreamRing& ring, uint32_t bytes) {
    if (bytes > m_buffer.size()) {
        // Half again, so a scene that grows a little each frame reallocates rarely, as far as a 32-bit size goes.
        const uint32_t room = bytes + std::min(bytes / 2, std::numeric_limits<uint32_t>::max() - bytes);
        Buffer grown(m_label, room, nullptr, 0);
        if (m_bytes > 0) grown.copyFrom(m_buffer.span(0, m_bytes));
        ring.retire(std::exchange(m_buffer, std::move(grown)));
    }
    m_bytes = bytes;
}

void DeviceStream::patch(StreamRing& ring, uint32_t offset, const void* data, uint32_t bytes) {
    if (bytes == 0) return;
    const bool held = VKM_GUARD(
        fits(offset, bytes, m_bytes),
        "%u bytes at %u overrun a %u byte span",
        bytes,
        offset,
        m_bytes
    );
    if (!held) return;
    const BufferSpan staged = ring.write(data, bytes);
    if (!staged) return;
    m_buffer.copyFrom(staged, offset);
}

} // namespace Vkm::OpenGL
