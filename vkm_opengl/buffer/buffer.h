#pragma once

#include <cstdint>
#include <string>

#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/object.h"

namespace Vkm::OpenGL {

/**
 * @brief A range of a buffer: a buffer's span(), or where a stream's write() or upload() put its bytes.
 *
 * The buffer is named, not implied, because a ring that outgrows itself moves to a new one mid-frame and what was written before stays where it was. A call given an empty one binds, feeds, copies or draws nothing.
 */
struct BufferSpan {
    GLuint   buffer = 0;
    uint32_t offset = 0;
    uint32_t bytes  = 0;

    /// Whether it holds any bytes.
    explicit operator bool() const { return bytes > 0; }
};

/**
 * @brief Bind @p span to an indexed binding point of @p target: the one way a block or a storage buffer is bound.
 *
 * @param target  GL_SHADER_STORAGE_BUFFER or GL_UNIFORM_BUFFER.
 * @param binding The binding point.
 * @param span    The range; one a StreamRing wrote must be bound in the frame it was written.
 */
void bindRange(GLenum target, uint32_t binding, const BufferSpan& span);

/**
 * @brief A buffer of GPU memory of a fixed size, with immutable storage: GL 4.5's buffers have no kind, so one is read as vertices, indices, a block, storage or draw commands, as each bind says.
 *
 * Empty when made by default; to give it another size, assign it a new one.
 */
class Buffer : public Object {
    public:
        /// No buffer: it holds nothing and binds nothing, and to clear it, assign it a made one.
        Buffer();

        /**
         * @brief Make a buffer of @p bytes, filled from @p data.
         *
         * @param label   What a debugger shows it as, cut to what the driver takes, as Object::adopt() says.
         * @param bytes   Its size; more than zero.
         * @param data    Its first contents; null leaves them undefined.
         * @param storage glNamedBufferStorage's flags: GL_DYNAMIC_STORAGE_BIT, the default, lets update() write it; 0 for one only the GPU writes once it is made.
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
         * @param data   The bytes; never null, but for none.
         * @param bytes  How many; with @p offset, within size(). None writes nothing.
         * @param offset Where in the buffer they land.
         */
        void update(const void* data, uint32_t bytes, uint32_t offset = 0);

        /**
         * @brief Copy @p source's bytes into this buffer at @p offset.
         *
         * @param source The range copied: a buffer's span(), or a stream's, in the frame it was written; of this buffer too, apart from the range written. An empty one copies nothing.
         * @param offset Where in this buffer it lands; with the span's bytes, within size().
         */
        void copyFrom(const BufferSpan& source, uint32_t offset = 0);

        /**
         * @brief Fill the whole buffer with one value repeated.
         *
         * @param internalFormat The sized format each repeat is stored as, e.g. GL_R32UI.
         * @param format         GL format of @p value, e.g. GL_RED_INTEGER.
         * @param type           GL type of its channels.
         * @param value          One repeat's worth; null fills with zeros.
         */
        void clear(GLenum internalFormat, GLenum format, GLenum type, const void* value);

        /**
         * @brief Read @p bytes from @p offset back into @p out.
         *
         * Waits for every command writing it: for a test or a bake, not a frame.
         *
         * @param offset Where the read begins.
         * @param bytes  How many bytes; with @p offset, within size(). None reads nothing.
         * @param out    Where they land, room for @p bytes; never null, but for none.
         */
        void read(uint32_t offset, uint32_t bytes, void* out) const;

        /// The whole buffer as a span; empty for no buffer.
        BufferSpan span() const { return BufferSpan{id(), 0, m_bytes}; }

        /**
         * @brief @p bytes of the buffer from @p offset, as a span.
         *
         * @param offset Where it begins.
         * @param bytes  How many; with @p offset, within size().
         * @return The span; with the library's asserts off, an empty one for one past size().
         */
        BufferSpan span(uint32_t offset, uint32_t bytes) const;

        /// Its size in bytes; 0 for no buffer, or once moved from.
        uint32_t size() const { return m_bytes; }

    private:
        uint32_t m_bytes = 0;
};

} // namespace Vkm::OpenGL
