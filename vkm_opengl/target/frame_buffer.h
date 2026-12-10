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
 * @brief A framebuffer: the textures a pass draws into, or the window's.
 *
 * Edited through direct state access, so only bind() changes what is drawn into. One made by default is the window's, GL's name 0: bound, cleared, blitted and captured as any other, and never deleted; it is given no texture. A draw or read buffer set as it is goes no further, as each set costs the driver the framebuffer's revalidation; the window's is sent each time, as every one made by default, or moved from, is that one framebuffer. A texture it holds that is deleted is let go of here too, as by every framebuffer holding it: GL itself lets go only where the framebuffer is bound.
 */
class FrameBuffer : public Object {
    public:
        static constexpr uint32_t REMEMBERED_DRAW_BUFFERS = 8;  ///< The longest list setDrawBuffers() remembers, as long as GL guarantees; a longer one is set every time.

        /// The window's framebuffer: its draw and read buffers are the surface's until set.
        FrameBuffer();

        /**
         * @brief Make a framebuffer holding nothing.
         *
         * @param label What a debugger shows it as, cut to what the driver takes, as Object::adopt() says.
         */
        explicit FrameBuffer(const std::string& label);
        ~FrameBuffer() override = default;

        FrameBuffer(const FrameBuffer& other) = delete;
        FrameBuffer& operator=(const FrameBuffer& other) = delete;

        FrameBuffer(FrameBuffer && other) noexcept = default;
        FrameBuffer& operator=(FrameBuffer && other) noexcept = default;

        /// Bind it, for drawing and reading both, unless it is bound already.
        void bind() const;

        /**
         * @brief Attach one level of @p texture at @p point, in place of what it held there: every layer of an array, a cube or a 3D texture, drawn into as a layered target.
         *
         * @param point   The attachment point: a color point, GL_COLOR_ATTACHMENT0 or one after it, below GL_MAX_COLOR_ATTACHMENTS; or GL_DEPTH_ATTACHMENT, GL_STENCIL_ATTACHMENT or GL_DEPTH_STENCIL_ATTACHMENT.
         * @param texture Held there until another is attached there, or it is deleted.
         * @param level   The level attached, below its shape().levels.
         */
        void attach(GLenum point, const Texture& texture, uint32_t level = 0);

        /**
         * @brief Attach @p texture at @p point, in place of what it held there.
         *
         * @param point   The attachment point, as the other attach() takes. GL's completeness asks every attachment of a framebuffer holding one multisampled texture to be multisampled alike, as isComplete() reports.
         * @param texture Held there until another is attached there, or it is deleted; a made one.
         */
        void attach(GLenum point, const MultisampleTexture& texture);

        /**
         * @brief Attach one layer of one level of @p texture at @p point, in place of what it held there: an array's layer, a 3D texture's slice, a cube's face, or layer * 6 + face of a cube array.
         *
         * @param point   The attachment point, as attach() takes.
         * @param texture Held there until another is attached there, or it is deleted: an array, a 3D texture or a cube, not a 2D texture.
         * @param level   The level attached, below its shape().levels.
         * @param layer   Below its layers(level).
         */
        void attachLayer(GLenum point, const Texture& texture, uint32_t level, uint32_t layer);

        /**
         * @brief Set which attachments draw buffers 0 to @p count - 1 write, unless they write them already.
         *
         * @param attachments Each draw buffer's attachment: GL_NONE, or a color point, as attach() takes, named once; the window's GL_BACK, GL_FRONT or GL_NONE. Never null, but for none.
         * @param count       How many draw buffers, and attachments: at most one for the window's.
         */
        void setDrawBuffers(const GLenum* attachments, uint32_t count);

        /**
         * @brief Set a single draw buffer for drawing, unless it is the one set already.
         *
         * @param attachment The attachment draw buffer 0 writes, as setDrawBuffers() takes one; the others write none.
         */
        void setDrawBuffer(GLenum attachment);

        /**
         * @brief Set the read buffer for pixel reads, unless it is set so already.
         *
         * @param attachment The attachment pixel reads and blits read, as setDrawBuffers() takes one.
         */
        void setReadBuffer(GLenum attachment);

        /**
         * @brief Clear one color draw buffer to @p rgba, whatever is bound.
         *
         * The color mask and the scissor test apply.
         *
         * @param drawBuffer The draw buffer's index.
         * @param rgba       Four values, for a float or normalized buffer.
         */
        void clearColor(uint32_t drawBuffer, const glm::vec4& rgba);

        /**
         * @brief Clear one unsigned-integer color draw buffer to @p rgba, whatever is bound.
         *
         * The color mask and the scissor test apply.
         *
         * @param drawBuffer The draw buffer's index.
         * @param rgba       Red, green, blue and alpha, as the draw buffer's unsigned format stores them.
         */
        void clearColorUnsigned(uint32_t drawBuffer, const glm::uvec4& rgba);

        /**
         * @brief Clear the depth attachment to @p depth, whatever is bound.
         *
         * It clears with depth writes off too, turning them on for the clear and back; the scissor test applies.
         *
         * @param depth What it is cleared to: 1 is GL's far plane, 0 a reversed one's.
         */
        void clearDepth(float depth);

        /**
         * @brief Check if the framebuffer is complete and ready for rendering, logging the status glCheckNamedFramebufferStatus gives when it is not.
         *
         * @return True if complete; false otherwise.
         */
        bool isComplete() const;

        /**
         * @brief Copy a rectangle of pixels from one framebuffer to another, scaled where the two rectangles differ in size, and mirrored on an axis whose two edges are given the other way round.
         *
         * The scissor test applies.
         *
         * @param source The framebuffer read from, its read buffer.
         * @param target The framebuffer written to, its draw buffers.
         * @param srcX0  The source rectangle's left, in pixels.
         * @param srcY0  Its bottom, in pixels.
         * @param srcX1  Its right, exclusive.
         * @param srcY1  Its top, exclusive.
         * @param dstX0  The target rectangle's left, in pixels.
         * @param dstY0  Its bottom, in pixels.
         * @param dstX1  Its right, exclusive.
         * @param dstY1  Its top, exclusive.
         * @param mask   What is copied: GL_COLOR_BUFFER_BIT, GL_DEPTH_BUFFER_BIT and GL_STENCIL_BUFFER_BIT, OR-ed.
         * @param filter GL_NEAREST, or GL_LINEAR where color alone is copied: how a rectangle of another size is read.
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
        DrawBuffers m_drawBuffers     = {GL_COLOR_ATTACHMENT0};  ///< As last set; GL's own at first.
        uint32_t    m_drawBufferCount = 1;                       ///< How many of m_drawBuffers; past REMEMBERED_DRAW_BUFFERS, a longer list, set again whatever it holds.
        GLenum      m_readBuffer      = GL_COLOR_ATTACHMENT0;    ///< As last set; GL's own at first.
};

} // namespace Vkm::OpenGL
