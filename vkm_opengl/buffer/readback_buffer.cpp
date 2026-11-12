#define VKM_LOG_CATEGORY "BUFFER"

#include "vkm_opengl/buffer/readback_buffer.h"

#include <cstddef>
#include <stdexcept>
#include <utility>

#include "vkm_log/assert.h"

#include "vkm_opengl/detail/error_handle.h"
#include "vkm_opengl/detail/state.h"
#include "vkm_opengl/detail/texture.h"
#include "vkm_opengl/target/frame_buffer.h"
#include "vkm_opengl/texture/texture.h"

namespace Vkm::OpenGL {

namespace {

constexpr GLbitfield READ_MAPPED = GL_MAP_READ_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;

size_t packedBytes(uint32_t width, uint32_t height, GLenum format, GLenum type) {
    // Rows tight, as load() packs them; 0 for a format or a type not known here, which no check then refuses.
    size_t channels = 0;
    switch (format) {
        case GL_RED: case GL_GREEN: case GL_BLUE: case GL_ALPHA: case GL_RED_INTEGER:
        case GL_DEPTH_COMPONENT: case GL_STENCIL_INDEX: case GL_DEPTH_STENCIL: channels = 1; break;
        case GL_RG: case GL_RG_INTEGER: channels = 2; break;
        case GL_RGB: case GL_BGR: case GL_RGB_INTEGER: channels = 3; break;
        case GL_RGBA: case GL_BGRA: case GL_RGBA_INTEGER: channels = 4; break;
        default: return 0;
    }
    size_t pixel = 0;
    switch (type) {
        case GL_UNSIGNED_BYTE: case GL_BYTE: pixel = channels; break;
        case GL_UNSIGNED_SHORT: case GL_SHORT: case GL_HALF_FLOAT: pixel = 2 * channels; break;
        case GL_UNSIGNED_INT: case GL_INT: case GL_FLOAT: pixel = 4 * channels; break;
        // Packed: one word a pixel, whatever the channels.
        case GL_UNSIGNED_INT_24_8: case GL_UNSIGNED_INT_10F_11F_11F_REV: case GL_UNSIGNED_INT_2_10_10_10_REV:
        case GL_UNSIGNED_INT_8_8_8_8: case GL_UNSIGNED_INT_8_8_8_8_REV: pixel = 4; break;
        default: return 0;
    }
    return pixel * static_cast<size_t>(width) * static_cast<size_t>(height);
}

[[nodiscard]] bool capturing(uint32_t size) {
    return VKM_GUARD(size > 0, "a readback buffer holding none captures nothing");
}

} // namespace

ReadbackBuffer::ReadbackBuffer(const std::string& label, uint32_t bytes)
    : m_buffer(label, bytes, nullptr, READ_MAPPED)
{
    if (m_buffer.size() == 0) return;
    VKM_OPENGL_CHECK(m_data = glMapNamedBufferRange(m_buffer.id(), 0, bytes, READ_MAPPED));
    if (m_data == nullptr) throw std::runtime_error("Readback buffer '" + label + "' could not be mapped");
}

ReadbackBuffer::~ReadbackBuffer() {
    unmap();
}

ReadbackBuffer::ReadbackBuffer(ReadbackBuffer && other) noexcept
    : m_buffer(std::move(other.m_buffer))
    , m_data(std::exchange(other.m_data, nullptr))
    , m_fence(std::move(other.m_fence)) {}

ReadbackBuffer& ReadbackBuffer::operator=(ReadbackBuffer && other) noexcept {
    if (this != &other) {
        unmap();
        m_buffer = std::move(other.m_buffer);
        m_data   = std::exchange(other.m_data, nullptr);
        m_fence  = std::move(other.m_fence);
    }
    return *this;
}

void ReadbackBuffer::unmap() noexcept {
    m_fence = Fence{};
    if (m_data != nullptr) VKM_OPENGL_CHECK(glUnmapNamedBuffer(m_buffer.id()));
    m_data = nullptr;
}

void ReadbackBuffer::capture(const Buffer& source) {
    if (!capturing(size())) return;
    const BufferSpan read = source.span(0, size());
    if (!read) return;
    m_buffer.copyFrom(read);
    m_fence.place();
}

template <typename Read>
void ReadbackBuffer::packInto(const Read& read) {
    GLint packing = 0;
    VKM_OPENGL_CHECK(glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &packing));
    VKM_OPENGL_CHECK(glBindBuffer(GL_PIXEL_PACK_BUFFER, m_buffer.id()));
    read(static_cast<GLsizei>(size()));
    VKM_OPENGL_CHECK(glBindBuffer(GL_PIXEL_PACK_BUFFER, static_cast<GLuint>(packing)));
    m_fence.place();
}

void ReadbackBuffer::capture(
    const Texture& texture,
    uint32_t level,
    uint32_t layer,
    GLenum format,
    GLenum type
) {
    if (!capturing(size()) || !levelHeld(level, texture.shape().levels)) return;
    if (!layerHeld(layer, texture.layers(level))) return;
    const uint32_t across = texture.width(level);
    const uint32_t down   = texture.height(level);
    const bool fit = VKM_GUARD(
        packedBytes(across, down, format, type) <= size(),
        "a %ux%u capture does not fit a %u byte readback buffer",
        across,
        down,
        size()
    );
    if (!fit) return;
    packInto([&](GLsizei room) {
        const auto at    = static_cast<GLint>(level);
        const auto which = static_cast<GLint>(layer);
        const auto w     = static_cast<GLsizei>(across);
        const auto h     = static_cast<GLsizei>(down);
        VKM_OPENGL_CHECK(
            glGetTextureSubImage(texture.id(), at, 0, 0, which, w, h, 1, format, type, room, nullptr)
        );
    });
}

void ReadbackBuffer::capture(
    const FrameBuffer& source,
    int32_t x,
    int32_t y,
    uint32_t width,
    uint32_t height,
    GLenum format,
    GLenum type
) {
    if (!capturing(size())) return;
    const bool fit = VKM_GUARD(
        width > 0 && height > 0 && packedBytes(width, height, format, type) <= size(),
        "a %ux%u capture is empty or does not fit a %u byte readback buffer",
        width,
        height,
        size()
    );
    if (!fit) return;
    // Pixels are read from the read framebuffer alone, which no direct-state call names.
    VKM_OPENGL_CHECK(glBindFramebuffer(GL_READ_FRAMEBUFFER, source.id()));
    packInto([&](GLsizei room) {
        const auto w = static_cast<GLsizei>(width);
        const auto h = static_cast<GLsizei>(height);
        VKM_OPENGL_CHECK(glReadnPixels(x, y, w, h, format, type, room, nullptr));
    });
    VKM_OPENGL_CHECK(glBindFramebuffer(GL_READ_FRAMEBUFFER, state().framebuffer));
}

bool ReadbackBuffer::arrived() {
    return m_fence.pending() && m_fence.passed();
}

void ReadbackBuffer::wait() {
    m_fence.wait();
}

void ReadbackBuffer::drop() {
    m_fence = Fence{};
}

} // namespace Vkm::OpenGL
