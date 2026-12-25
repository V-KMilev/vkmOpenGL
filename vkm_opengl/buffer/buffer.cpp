#define VKM_LOG_CATEGORY "BUFFER"

#include "vkm_opengl/buffer/buffer.h"

#include <utility>

#include "vkm_log/assert.h"

#include "vkm_opengl/detail/error_handle.h"
#include "vkm_opengl/detail/range.h"
#include "vkm_opengl/detail/state.h"

namespace Vkm::OpenGL {

void bindRange(GLenum target, uint32_t binding, const BufferSpan& span) {
    const bool indexed = target == GL_SHADER_STORAGE_BUFFER || target == GL_UNIFORM_BUFFER;
    if (!VKM_GUARD(indexed, "a range bound at 0x%x, not a storage or a uniform buffer", target)) return;
    if (!span) return;
    const bool aligned = VKM_GUARD(
        span.offset % MOST_OFFSET_ALIGNMENT == 0,
        "a range bound from offset %u, not a multiple of %u",
        span.offset,
        MOST_OFFSET_ALIGNMENT
    );
    if (!aligned) return;
    VKM_OPENGL_CHECK(glBindBufferRange(target, binding, span.buffer, span.offset, span.bytes));
}

Buffer::Buffer() : Object(Kind::Buffer) {}

Buffer::Buffer(const std::string& label, uint32_t bytes, const void* data, GLbitfield storage)
    : Object(Kind::Buffer)
{
    if (!VKM_GUARD(bytes > 0, "buffer '%s' made of no bytes", label.c_str())) return;
    GLuint name = 0;
    VKM_OPENGL_CHECK(glCreateBuffers(1, &name));
    if (!adopt(name, label)) return;
    VKM_OPENGL_CHECK(glNamedBufferStorage(name, bytes, data, storage));
    m_bytes    = bytes;
    m_writable = (storage & GL_DYNAMIC_STORAGE_BIT) != 0;
    rememberKept(State::KeptBuffer{name, bytes});
}

Buffer::Buffer(Buffer && other) noexcept
    : Object(std::move(other))
    , m_bytes(std::exchange(other.m_bytes, 0u))
    , m_writable(std::exchange(other.m_writable, false)) {}

Buffer& Buffer::operator=(Buffer && other) noexcept {
    if (this != &other) {
        Object::operator=(std::move(other));
        m_bytes    = std::exchange(other.m_bytes, 0u);
        m_writable = std::exchange(other.m_writable, false);
    }
    return *this;
}

void Buffer::update(const void* data, uint32_t bytes, uint32_t offset) {
    if (bytes == 0) return;
    if (!VKM_GUARD(data != nullptr, "a buffer given no bytes to write")) return;
    const bool held = VKM_GUARD(
            fits(offset, bytes, m_bytes),
            "%u bytes at %u overrun a %u byte buffer",
            bytes,
            offset,
            m_bytes
        )
        && VKM_GUARD(
            m_writable,
            "%u bytes written to buffer %u, which was made without GL_DYNAMIC_STORAGE_BIT",
            bytes,
            id()
        );
    if (!held) return;
    VKM_OPENGL_CHECK(glNamedBufferSubData(id(), offset, bytes, data));
}

void Buffer::copyFrom(const BufferSpan& source, uint32_t offset) {
    if (!source) return;
    // A span written by hand may end past 32 bits.
    const uint64_t read  = source.offset;
    const uint64_t write = offset;
    const bool apart = source.buffer != id() || read + source.bytes <= write || write + source.bytes <= read;
    const bool held  = VKM_GUARD(
            fits(offset, source.bytes, m_bytes),
            "%u bytes copied to %u of a %u byte buffer",
            source.bytes,
            offset,
            m_bytes
        )
        && VKM_GUARD(
            apart,
            "%u bytes of buffer %u copied over themselves, from %u to %u",
            source.bytes,
            id(),
            source.offset,
            offset
        );
    if (!held) return;
    const auto from = static_cast<GLintptr>(source.offset);
    VKM_OPENGL_CHECK(glCopyNamedBufferSubData(source.buffer, id(), from, offset, source.bytes));
}

BufferSpan Buffer::span(uint32_t offset, uint32_t bytes) const {
    const bool held = VKM_GUARD(
        fits(offset, bytes, m_bytes),
        "%u bytes at %u overrun a %u byte buffer",
        bytes,
        offset,
        m_bytes
    );
    if (!held) return {};
    return BufferSpan{id(), offset, bytes};
}

void Buffer::clear(GLenum internalFormat, GLenum format, GLenum type, const void* value) {
    if (!named(__func__)) return;
    VKM_OPENGL_CHECK(glClearNamedBufferData(id(), internalFormat, format, type, value));
}

void Buffer::read(uint32_t offset, uint32_t bytes, void* out) const {
    if (bytes == 0) return;
    if (!VKM_GUARD(out != nullptr, "a buffer read into nothing")) return;
    const bool held = VKM_GUARD(
        fits(offset, bytes, m_bytes),
        "%u bytes at %u overrun a %u byte buffer",
        bytes,
        offset,
        m_bytes
    );
    if (!held) return;
    VKM_OPENGL_CHECK(glGetNamedBufferSubData(id(), offset, bytes, out));
}

} // namespace Vkm::OpenGL
