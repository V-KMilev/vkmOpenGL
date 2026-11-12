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
 * @brief A buffer the GPU copies into and the CPU reads once the copy has finished, without waiting for it.
 *
 * Mapped for reading for its whole life (persistent and coherent), so a read is a pointer, not a map. A capture copies and places a fence; data() is the copy once arrived() says it has landed. Several in turn let the CPU read a few frames behind the GPU.
 */
class ReadbackBuffer {
    public:
        /// No buffer: it holds nothing, and to capture, assign it a made one.
        ReadbackBuffer() = default;

        /**
         * @brief Make and map @p bytes of storage.
         *
         * @param label What a debugger shows its buffer as.
         * @param bytes Its size; more than zero.
         * @throws std::runtime_error When the driver will not map it, having let it go.
         */
        ReadbackBuffer(const std::string& label, uint32_t bytes);
        ~ReadbackBuffer();

        ReadbackBuffer(const ReadbackBuffer& other) = delete;
        ReadbackBuffer& operator=(const ReadbackBuffer& other) = delete;

        ReadbackBuffer(ReadbackBuffer && other) noexcept;
        ReadbackBuffer& operator=(ReadbackBuffer && other) noexcept;

        /**
         * @brief Copy the first size() bytes of @p source, and mark when they land.
         *
         * @param source The buffer read from, of at least size() bytes.
         */
        void capture(const Buffer& source);

        /**
         * @brief Copy one layer of one level of @p texture, and mark when it lands.
         *
         * Read into the start of this buffer, rows bottom first and tightly packed. A layer is an array's layer, a 3D texture's slice, a cube's face, or layer * 6 + face of a cube array; 0 for a 2D texture. The pixel pack buffer bound is put back after.
         *
         * @param texture Read as it is when the GPU reaches the copy.
         * @param level   Below its shape().levels.
         * @param layer   Below its layers(level).
         * @param format  GL format of what is read, e.g. GL_RGBA.
         * @param type    GL type of each channel, e.g. GL_UNSIGNED_BYTE; the layer must fit in size(), which the library checks for the formats and types it knows.
         */
        void capture(const Texture& texture, uint32_t level, uint32_t layer, GLenum format, GLenum type);

        /**
         * @brief Copy a rectangle of @p source's read buffer, and mark when it lands.
         *
         * Read into the start of this buffer, rows bottom first and tightly packed. The framebuffer read from is then the one FrameBuffer::bind() last bound again, and the pixel pack buffer bound is put back.
         *
         * @param source The framebuffer read: one made by default is the window's.
         * @param x      Left, in pixels from its lower left.
         * @param y      Bottom, likewise.
         * @param width  Width in pixels, more than zero.
         * @param height Height in pixels, more than zero; the rectangle must fit in size(), which the library checks for the formats and types it knows.
         * @param format GL format of what is read, e.g. GL_RGBA.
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
         * @brief Whether the capture in flight has landed, asked without waiting.
         *
         * True once for a capture, which is then no longer in flight. A check that fails, as with no context current, is logged and ends the capture: pending() is then false, and it never arrives.
         *
         * @return False while it is in flight, and with none in flight.
         */
        bool arrived();

        /**
         * @brief Block until the capture in flight has landed, for a host that cannot wait for arrived(), as one closing with a capture in flight.
         *
         * data() is then the copy, unless the wait failed, which is logged; no capture is in flight after. Returns at once with none.
         */
        void wait();

        /// Whether a capture is in flight.
        bool pending() const { return m_fence.pending(); }

        /// Forget a capture in flight: it is never read.
        void drop();

        /// The copy, coherent with the GPU: read only once arrived() says it has landed.
        const void* data() const { return m_data; }

        /// Its size in bytes; 0 for one made by default, or once moved from.
        uint32_t size() const { return m_buffer.size(); }

    private:
        /// Unmap the buffer, before it goes.
        void unmap() noexcept;

        /// Read into this buffer through the pixel pack binding, as @p read does, putting the binding back after, and mark when it lands.
        template <typename Read>
        void packInto(const Read& read);

    private:
        Buffer      m_buffer;
        const void* m_data = nullptr;
        Fence       m_fence;
};

} // namespace Vkm::OpenGL
