#pragma once

#include <cstdint>
#include <string>

#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/buffer/fence.h"
#include "vkm_opengl/core/gl.h"

namespace Vkm::OpenGL {

class FrameBuffer;
class Texture;

/**
 * @brief A buffer that the GPU copies into and the CPU reads later, without waiting for the GPU.
 *
 * capture() asks for the copy, arrived() says when it has landed, and data() then points at it.
 */
class ReadbackBuffer {
    public:
        /// Make an empty readback buffer, which captures nothing.
        ReadbackBuffer() = default;

        /**
         * @brief Make @p bytes of storage, and map it.
         *
         * @param label The name a GPU debugger shows.
         * @param bytes The size, more than zero.
         * @throws std::runtime_error When the driver cannot map the buffer.
         */
        ReadbackBuffer(const std::string& label, uint32_t bytes);
        ~ReadbackBuffer();

        ReadbackBuffer(const ReadbackBuffer& other) = delete;
        ReadbackBuffer& operator=(const ReadbackBuffer& other) = delete;

        ReadbackBuffer(ReadbackBuffer && other) noexcept;
        ReadbackBuffer& operator=(ReadbackBuffer && other) noexcept;

        /**
         * @brief Copy the first size() bytes of @p source.
         *
         * @param source The buffer to read, of at least size() bytes.
         */
        void capture(const Buffer& source);

        /**
         * @brief Copy one layer of one level of @p texture, the bottom row first and the rows tightly packed.
         *
         * @param texture The texture to read.
         * @param level   Below the texture's shape().levels.
         * @param layer   Below the texture's layers(level): an array's layer, a 3D texture's slice, a cube's face, or layer * 6 + face of a cube array.
         * @param format  GL format the pixels are written in, e.g. GL_RGBA.
         * @param type    GL type of each channel, e.g. GL_UNSIGNED_BYTE. The layer must fit in size(), which is checked for the formats and types the library knows.
         */
        void capture(const Texture& texture, uint32_t level, uint32_t layer, GLenum format, GLenum type);

        /**
         * @brief Copy a rectangle of @p source's read buffer, the bottom row first and the rows tightly packed.
         *
         * Afterwards the framebuffer bound for reading is the one that FrameBuffer::bind() last bound.
         *
         * @param source The framebuffer to read. One made by default is the window's.
         * @param x      Left edge, in pixels from the lower left corner.
         * @param y      Bottom edge, in pixels from the same corner.
         * @param width  In pixels, more than zero.
         * @param height In pixels, more than zero. The rectangle must fit in size(), which is checked for the formats and types the library knows.
         * @param format GL format the pixels are written in, e.g. GL_RGBA.
         * @param type   GL type of each channel, e.g. GL_UNSIGNED_BYTE.
         */
        void capture(
            const FrameBuffer& source,
            int32_t x,
            int32_t y,
            uint32_t width,
            uint32_t height,
            GLenum format,
            GLenum type
        );

        /**
         * @brief Whether the capture in flight has landed.
         *
         * It does not wait, and answers true once for each capture. It also sends the capture to the GPU, so a caller that keeps asking gets it with no flush of its own.
         *
         * @return False while the capture is in flight, and when there is none. A check that fails, e.g. with no context current, is logged and ends the capture, which then never arrives.
         */
        bool arrived();

        /**
         * @brief Wait until the capture in flight has landed.
         *
         * With none it returns at once.
         *
         * Afterwards data() holds the copy, unless the wait failed, which is logged.
         */
        void wait();

        /// Whether a capture is in flight.
        bool pending() const { return m_fence.pending(); }

        /// Forget the capture in flight, which then never arrives.
        void drop();

        /**
         * @brief The copy.
         *
         * Read it only once arrived() has answered true or wait() has returned.
         */
        const void* data() const { return m_data; }

        /**
         * @brief In bytes.
         *
         * 0 for an empty readback buffer.
         */
        uint32_t size() const { return m_buffer.size(); }

    private:
        /// Forget a capture in flight, and unmap the buffer.
        void unmap() noexcept;

        /**
         * @brief Read pixels into this buffer, and fence the copy.
         *
         * The buffer bound for pixel packing before is bound again.
         *
         * @tparam Read Takes a GLsizei.
         * @param read Callable as void(GLsizei), given the bytes there is room for.
         */
        template <typename Read>
        void packInto(const Read& read);

    private:
        Buffer      m_buffer;
        const void* m_data = nullptr;
        Fence       m_fence;
};

} // namespace Vkm::OpenGL
