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
    for (Region& region : m_regions) unmap(region);
}

void StreamRing::unmap(Region& region) noexcept {
    if (region.mapped != nullptr) VKM_OPENGL_CHECK(glUnmapNamedBuffer(region.buffer.id()));
    region.mapped = nullptr;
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

    // What the region would have had to hold, so that the next frame like this one fits better.
    if (!OpenGL::fits(m_cursor, bytes, m_regionBytes)) {
        m_regionBytes = std::min(grownTo(m_cursor + bytes), MOST_REGION_BYTES);
    }
    if (!m_open) open();
    if (!fits(bytes)) remake();

    Region& region        = m_regions[m_region];
    const uint32_t offset = m_cursor;
    std::memcpy(region.mapped + offset, data, bytes);
    m_cursor = alignUp(m_cursor + bytes, m_alignment);
    return BufferSpan{region.buffer.id(), offset, bytes};
}

bool StreamRing::fits(uint32_t bytes) const {
    // Between frames the next region opens with the ring's room; one given more since it opened has less.
    const uint32_t room = m_open ? m_regions[m_region].buffer.size() : m_regionBytes;
    // The aligned cursor may lie past the end of a region whose size is no multiple of the alignment.
    return bytes == 0 || OpenGL::fits(m_cursor, bytes, room);
}

void StreamRing::reserve(uint32_t bytes) {
    const bool held = VKM_GUARD(
        bytes <= MOST_REGION_BYTES,
        "%u bytes reserved in a stream, past the %u a region holds",
        bytes,
        MOST_REGION_BYTES
    );
    if (held) m_regionBytes = std::max(m_regionBytes, bytes);
}

bool StreamRing::sized() const {
    return std::all_of(m_regions.begin(), m_regions.end(), [this](const Region& region) {
        return region.buffer.size() >= m_regionBytes;
    });
}

void StreamRing::endFrame() {
    const bool wrote = m_open;
    if (!wrote) open();
    const bool retired = !m_retired.empty() && m_retired.back().frame == m_frame;
    // A fence makes the driver hand its commands to the GPU early, so one is placed only where something waits for the frame.
    if (wrote || retired) m_regions[m_region].fence.place();
    m_open   = false;
    m_cursor = 0;
    ++m_frame;
}

void StreamRing::retire(Buffer buffer) {
    if (buffer.id() != 0) m_retired.push_back(Retired{std::move(buffer), m_frame});
}

void StreamRing::open() {
    m_region = (m_region + 1) % FRAMES_IN_FLIGHT;
    m_regions[m_region].fence.wait();
    // The wait saw the fence of FRAMES_IN_FLIGHT frames ago pass, and a frame that retired a buffer placed one.
    const auto done = [this](const Retired& retired) { return retired.frame + FRAMES_IN_FLIGHT <= m_frame; };
    m_retired.erase(std::remove_if(m_retired.begin(), m_retired.end(), done), m_retired.end());

    m_open = true;
    if (m_regions[m_region].buffer.size() < m_regionBytes) remake();
}

void StreamRing::remake() {
    if (m_alignment == 0) m_alignment = spanAlignment();
    if (m_regions[m_region].buffer.id() == 0) {
        // All in one frame, which the ring's user can end before play.
        for (Region& region : m_regions) make(region);
    } else {
        make(m_regions[m_region]);
    }
    m_cursor = 0;
}

void StreamRing::make(Region& region) {
    unmap(region);
    // The open frame's writes are read from the old buffer; with none, opening waited for its last reader.
    if (m_cursor > 0) retire(std::move(region.buffer));

    region.buffer = Buffer("stream ring", m_regionBytes, nullptr, MAPPING);
    void* mapped = nullptr;
    VKM_OPENGL_CHECK(mapped = glMapNamedBufferRange(region.buffer.id(), 0, m_regionBytes, MAPPING));
    region.mapped = static_cast<uint8_t*>(mapped);
    // A write in the middle of a frame cannot throw, and its data has nowhere to go.
    if (region.mapped == nullptr) {
        LOG_FATAL("The driver mapped none of the %u bytes the frame's stream needs", m_regionBytes);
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
