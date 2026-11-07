#define VKM_LOG_CATEGORY "BUFFER"

#include "vkm_opengl/buffer/stream_ring.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <utility>

#include "vkm_log/assert.h"
#include "vkm_log/logger.h"

#include "vkm_opengl/detail/error_handle.h"
#include "vkm_opengl/detail/range.h"

namespace Vkm::OpenGL {

namespace {

constexpr GLbitfield MAPPING = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;

uint32_t alignUp(uint32_t bytes, uint32_t alignment) {
    // For a power of two, as spanAlignment() returns.
    return (bytes + alignment - 1) & ~(alignment - 1);
}

uint32_t spanAlignment() {
    // A vertex fetch, an indirect command and a pixel transfer need a value to start at a multiple of its size.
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

StreamRing::StreamRing(uint32_t regionBytes) {
    const bool held = VKM_GUARD(
        regionBytes > 0 && regionBytes <= MOST_REGION_BYTES,
        "a stream made with a region of %u bytes, not 1 to %u",
        regionBytes,
        MOST_REGION_BYTES
    );
    if (held) m_regionBytes = regionBytes;
}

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

    if (m_mapped == nullptr || !fits(bytes)) grow(bytes);
    const uint32_t offset = m_region * regionStride() + m_cursor;
    std::memcpy(m_mapped + offset, data, bytes);
    m_cursor = alignUp(m_cursor + bytes, m_alignment);
    return BufferSpan{m_buffer.id(), offset, bytes};
}

bool StreamRing::fits(uint32_t bytes) const {
    // The aligned cursor may lie past the end of a region whose size is no multiple of the alignment.
    return bytes == 0 || OpenGL::fits(m_cursor, bytes, m_regionBytes);
}

void StreamRing::endFrame() {
    const bool wrote   = m_open;
    const bool retired = !m_retired.empty() && m_retired.back().frame == m_frame;
    if (!wrote) open();
    // A fence makes the driver hand its commands to the GPU early, so one is placed only where something waits for the frame.
    if (wrote || retired) m_fences[m_region].place();
    m_open   = false;
    m_cursor = 0;
    ++m_frame;
}

void StreamRing::retire(Buffer buffer) {
    if (buffer.id() != 0) m_retired.push_back(Retired{std::move(buffer), m_frame});
}

void StreamRing::open() {
    m_region = (m_region + 1) % FRAMES_IN_FLIGHT;
    m_fences[m_region].wait();
    // The wait saw the fence of FRAMES_IN_FLIGHT frames ago pass, and a frame that retired a buffer placed one.
    const auto done = [this](const Retired& retired) { return retired.frame + FRAMES_IN_FLIGHT <= m_frame; };
    m_retired.erase(std::remove_if(m_retired.begin(), m_retired.end(), done), m_retired.end());

    m_open = true;
}

void StreamRing::grow(uint32_t bytes) {
    if (m_buffer.id() == 0) {
        m_alignment = spanAlignment();
    } else {
        // What this frame has written is still read from the old buffer.
        unmap();
        retire(std::move(m_buffer));
    }
    // What the region would have had to hold, so that the next frame like this one fits better.
    if (!fits(bytes)) m_regionBytes = std::min(grownTo(m_cursor + bytes), MOST_REGION_BYTES);

    const auto size = static_cast<GLsizeiptr>(regionStride()) * FRAMES_IN_FLIGHT;
    m_buffer = Buffer("stream ring", static_cast<uint32_t>(size), nullptr, MAPPING);
    void* mapped = nullptr;
    VKM_OPENGL_CHECK(mapped = glMapNamedBufferRange(m_buffer.id(), 0, size, MAPPING));
    m_mapped = static_cast<uint8_t*>(mapped);
    m_cursor = 0;
    // A write in the middle of a frame cannot throw, and its data has nowhere to go.
    if (m_mapped == nullptr) {
        LOG_FATAL(
            "The driver mapped none of the %u bytes the frame's stream needs",
            static_cast<uint32_t>(size)
        );
        Vkm::Log::stopProgram();
    }
}

uint32_t StreamRing::regionStride() const {
    return alignUp(m_regionBytes, m_alignment);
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
    // The new data replaces everything, so resize() copies nothing.
    m_bytes = 0;
    resize(ring, bytes);
    m_buffer.copyFrom(staged);
    return span();
}

void DeviceStream::reserve(StreamRing& ring, uint32_t bytes) {
    if (bytes <= m_buffer.size()) return;
    Buffer grown(m_label, grownTo(bytes), nullptr, 0);
    if (m_bytes > 0) grown.copyFrom(m_buffer.span(0, m_bytes));
    ring.retire(std::exchange(m_buffer, std::move(grown)));
}

void DeviceStream::resize(StreamRing& ring, uint32_t bytes) {
    reserve(ring, bytes);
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
