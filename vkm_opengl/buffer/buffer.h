#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>
#include <string>

#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/object.h"

namespace Vkm::OpenGL {

/**
 * @brief A range of bytes in a buffer.
 *
 * A call that takes a span does nothing with an empty one.
 */
struct BufferSpan {
    GLuint   buffer = 0;  ///< Two spans of one StreamRing may name different buffers.
    uint32_t offset = 0;
    uint32_t bytes  = 0;

    /// Whether it holds any bytes.
    explicit operator bool() const { return bytes > 0; }
};

constexpr uint32_t MOST_OFFSET_ALIGNMENT = 256;  ///< A range that starts at a multiple of this many bytes can be bound on every driver. OpenGL lets none ask for more.

/**
 * @brief Bind @p span to an indexed binding point, where a shader's block reads it.
 *
 * @param target  GL_SHADER_STORAGE_BUFFER or GL_UNIFORM_BUFFER.
 * @param binding The binding point.
 * @param span    The range to bind. Its offset must be a multiple of MOST_OFFSET_ALIGNMENT, as a StreamRing's is, so that every driver takes it. Bind a StreamRing's span in the frame it was written.
 */
void bindRange(GLenum target, uint32_t binding, const BufferSpan& span);

/**
 * @brief The size of the buffer that takes the place of one too small for @p bytes.
 *
 * @param bytes What it must hold.
 * @return Half as much again, up to the largest size a buffer has. Growth by a share keeps the copies in proportion to the data, however slowly it grows.
 */
inline uint32_t grownTo(uint32_t bytes) {
    return bytes + std::min(bytes / 2, std::numeric_limits<uint32_t>::max() - bytes);
}

/**
 * @brief GPU memory of a fixed size.
 *
 * To change the size, assign a new Buffer.
 */
class Buffer : public Object {
    public:
        /**
         * @brief Make an empty buffer, which binds nothing.
         *
         * Assign it a real one before clear().
         */
        Buffer();

        /**
         * @brief Make a buffer of @p bytes, and fill it from @p data.
         *
         * @param label   The name a GPU debugger shows.
         * @param bytes   The size, more than zero.
         * @param data    The first contents. Null leaves them undefined.
         * @param storage The flags of glNamedBufferStorage. update() needs GL_DYNAMIC_STORAGE_BIT. 0 is for a buffer that only the GPU writes after this.
         */
        Buffer(
            const std::string& label,
            uint32_t bytes,
            const void* data = nullptr,
            GLbitfield storage = GL_DYNAMIC_STORAGE_BIT
        );
        ~Buffer() override = default;

        Buffer(const Buffer& other) = delete;
        Buffer& operator=(const Buffer& other) = delete;

        Buffer(Buffer && other) noexcept;
        Buffer& operator=(Buffer && other) noexcept;

        /**
         * @brief Write @p bytes of @p data at @p offset.
         *
         * Only a buffer made with GL_DYNAMIC_STORAGE_BIT takes them.
         *
         * @param data   Null only when @p bytes is 0.
         * @param bytes  How many. The write must end within size(). 0 writes nothing.
         * @param offset Where in the buffer the bytes land.
         */
        void update(const void* data, uint32_t bytes, uint32_t offset = 0);

        /**
         * @brief Copy the bytes of @p source into this buffer at @p offset.
         *
         * @param source The range to copy. It may be of this buffer, if it does not overlap the range written.
         * @param offset Where in this buffer the bytes land. They must end within size().
         */
        void copyFrom(const BufferSpan& source, uint32_t offset = 0);

        /**
         * @brief Fill the whole buffer with copies of one value.
         *
         * @param internalFormat The sized format each copy is stored in, e.g. GL_R32UI.
         * @param format         GL format of @p value, e.g. GL_RED_INTEGER.
         * @param type           GL type of each channel of @p value.
         * @param value          One copy's data. Null fills the buffer with zeros.
         */
        void clear(GLenum internalFormat, GLenum format, GLenum type, const void* value);

        /**
         * @brief Read @p bytes from @p offset into @p out.
         *
         * It waits until the GPU has written them.
         *
         * @param offset Where in the buffer the read begins.
         * @param bytes  How many. The read must end within size(). 0 reads nothing.
         * @param out    Room for @p bytes. Null only when @p bytes is 0.
         */
        void read(uint32_t offset, uint32_t bytes, void* out) const;

        /**
         * @brief The whole buffer as a span.
         *
         * Empty for an empty buffer.
         */
        BufferSpan span() const { return BufferSpan{id(), 0, m_bytes}; }

        /**
         * @brief A range of the buffer as a span.
         *
         * @param offset Where in the buffer the range begins.
         * @param bytes  How many bytes it holds. The range must end within size().
         * @return The span. With the library's asserts off, an empty one for a range past size().
         */
        BufferSpan span(uint32_t offset, uint32_t bytes) const;

        /**
         * @brief In bytes.
         *
         * 0 for an empty buffer.
         */
        uint32_t size() const { return m_bytes; }

    private:
        uint32_t m_bytes    = 0;
        bool     m_writable = false;  ///< Made with GL_DYNAMIC_STORAGE_BIT.
};

} // namespace Vkm::OpenGL
