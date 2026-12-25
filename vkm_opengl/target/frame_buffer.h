#pragma once

#include <array>
#include <cstdint>
#include <string>

#include <glm/glm.hpp>

#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/object.h"

namespace Vkm::OpenGL {

class MultisampleTexture;
class Texture;

/**
 * @brief The textures that a pass draws into, or the window's own framebuffer.
 *
 * One made by default is the window's, which takes no texture. Only bind() changes what is drawn into.
 */
class FrameBuffer : public Object {
    public:
        static constexpr uint32_t REMEMBERED_DRAW_BUFFERS = 8;  ///< GL guarantees this many. setDrawBuffers() sends a longer list every time.

        /**
         * @brief Make an object for the window's framebuffer.
         *
         * Its draw and read buffers are the surface's own until they are set.
         */
        FrameBuffer();

        /**
         * @brief Make a framebuffer that holds no texture.
         *
         * @param label The name a GPU debugger shows.
         */
        explicit FrameBuffer(const std::string& label);
        ~FrameBuffer() override = default;

        FrameBuffer(const FrameBuffer& other) = delete;
        FrameBuffer& operator=(const FrameBuffer& other) = delete;

        FrameBuffer(FrameBuffer && other) noexcept = default;
        FrameBuffer& operator=(FrameBuffer && other) noexcept = default;

        /// Bind the framebuffer for both drawing and reading.
        void bind() const;

        /**
         * @brief Attach one level of @p texture at @p point, in place of what was there.
         *
         * A level with several layers is attached whole, as a layered target.
         *
         * @param point   GL_COLOR_ATTACHMENT0 or one after it, below GL_MAX_COLOR_ATTACHMENTS, or GL_DEPTH_ATTACHMENT, GL_STENCIL_ATTACHMENT or GL_DEPTH_STENCIL_ATTACHMENT.
         * @param texture It stays attached until another takes its place, or until it is deleted.
         * @param level   Below the texture's shape().levels.
         */
        void attach(GLenum point, const Texture& texture, uint32_t level = 0);

        /**
         * @brief Attach a multisampled texture at @p point, in place of what was there.
         *
         * @param point   As the other attach() takes it. Every attachment must then be multisampled alike, or isComplete() says no.
         * @param texture Not an empty one. It stays attached until another takes its place, or until it is deleted.
         */
        void attach(GLenum point, const MultisampleTexture& texture);

        /**
         * @brief Attach one layer of one level of @p texture at @p point, in place of what was there.
         *
         * @param point   As attach() takes it.
         * @param texture An array, a 3D texture or a cube, not a 2D texture. It stays attached until another takes its place, or until it is deleted.
         * @param level   Below the texture's shape().levels.
         * @param layer   Below the texture's layers(level): an array's layer, a 3D texture's slice, a cube's face, or layer * 6 + face of a cube array.
         */
        void attachLayer(GLenum point, const Texture& texture, uint32_t level, uint32_t layer);

        /**
         * @brief Set which attachment each draw buffer writes.
         *
         * @param attachments For each draw buffer from 0 on, GL_NONE or a color point as attach() takes it, and no point twice. For the window's framebuffer GL_BACK, GL_FRONT or GL_NONE. Null only when @p count is 0.
         * @param count       How many the list sets. At most one for the window's framebuffer.
         */
        void setDrawBuffers(const GLenum* attachments, uint32_t count);

        /**
         * @brief Set the one attachment that draws write.
         *
         * @param attachment What draw buffer 0 writes, as setDrawBuffers() takes it. The others write none.
         */
        void setDrawBuffer(GLenum attachment);

        /**
         * @brief Set the attachment that pixel reads and blits read.
         *
         * @param attachment As setDrawBuffers() takes it.
         */
        void setReadBuffer(GLenum attachment);

        /**
         * @brief Clear one color draw buffer.
         *
         * The framebuffer need not be bound. The color mask and the scissor test apply.
         *
         * @param drawBuffer The draw buffer's index.
         * @param rgba       For a buffer of a float or a normalized format.
         */
        void clearColor(uint32_t drawBuffer, const glm::vec4& rgba);

        /**
         * @brief Clear one color draw buffer of an unsigned integer format.
         *
         * The framebuffer need not be bound. The color mask and the scissor test apply.
         *
         * @param drawBuffer The draw buffer's index.
         * @param rgba       As the buffer's format stores them.
         */
        void clearColorUnsigned(uint32_t drawBuffer, const glm::uvec4& rgba);

        /**
         * @brief Clear the depth attachment, even while depth writes are off.
         *
         * The framebuffer need not be bound. The scissor test applies.
         *
         * @param depth The far plane is 1, or 0 with reversed depth.
         */
        void clearDepth(float depth);

        /**
         * @brief Whether the framebuffer is complete, which means ready to draw into.
         *
         * @return When it is not, the log says why.
         */
        bool isComplete() const;

        /**
         * @brief Copy a rectangle of pixels from one framebuffer to another.
         *
         * The scissor test applies.
         *
         * Rectangles of different sizes scale the pixels. An axis whose two edges are swapped is mirrored.
         *
         * @param source The framebuffer to read, through its read buffer.
         * @param target The framebuffer to write, through its draw buffers.
         * @param srcX0  The left edge of the source rectangle, in pixels.
         * @param srcY0  Its bottom edge, in pixels.
         * @param srcX1  Its right edge, exclusive.
         * @param srcY1  Its top edge, exclusive.
         * @param dstX0  The left edge of the target rectangle, in pixels.
         * @param dstY0  Its bottom edge, in pixels.
         * @param dstX1  Its right edge, exclusive.
         * @param dstY1  Its top edge, exclusive.
         * @param mask   GL_COLOR_BUFFER_BIT, GL_DEPTH_BUFFER_BIT and GL_STENCIL_BUFFER_BIT, OR-ed.
         * @param filter GL_NEAREST, or GL_LINEAR when color alone is copied.
         */
        static void blit(
            const FrameBuffer& source,
            FrameBuffer& target,
            int32_t srcX0,
            int32_t srcY0,
            int32_t srcX1,
            int32_t srcY1,
            int32_t dstX0,
            int32_t dstY0,
            int32_t dstX1,
            int32_t dstY1,
            GLbitfield mask,
            GLenum filter
        );

    private:
        using DrawBuffers = std::array<GLenum, REMEMBERED_DRAW_BUFFERS>;

    private:
        DrawBuffers m_drawBuffers     = {GL_COLOR_ATTACHMENT0};  ///< As last set. At first, GL's own.
        uint32_t    m_drawBufferCount = 1;                       ///< When more than REMEMBERED_DRAW_BUFFERS, the last list was too long to remember, and the next one is sent whatever it holds.
        GLenum      m_readBuffer      = GL_COLOR_ATTACHMENT0;    ///< As last set. At first, GL's own.
};

} // namespace Vkm::OpenGL
