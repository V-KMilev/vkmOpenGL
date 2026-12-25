#pragma once

#include <chrono>
#include <cstdint>
#include <vector>

#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/core/gl.h"

namespace Vkm::OpenGL {

class MultisampleTexture;
class Texture;

/**
 * @brief Keeps every texture and buffer of the library in use, by copying a little from each in turn.
 *
 * A driver moves memory that the GPU left unused for minutes out of video memory, and the frame it does so in waits. docs/how-it-works.md, "Memory kept in place", says why a copy keeps the memory in place.
 */
class InUseRing {
    public:
        static constexpr std::chrono::seconds ROUND{60};  ///< How often each texture and buffer is copied from. docs/how-it-works.md, "Memory kept in place", says where it comes from.

        /**
         * @brief Make the buffer that copies from buffers go into.
         *
         * The texture that copies of a format go into is made at the first touch() after that format first comes.
         */
        InUseRing();
        ~InUseRing();

        InUseRing(const InUseRing& other) = delete;
        InUseRing& operator=(const InUseRing& other) = delete;

        InUseRing(InUseRing && other) = delete;
        InUseRing& operator=(InUseRing && other) = delete;

        /**
         * @brief Copy a corner of each texture and the first bytes of each buffer whose turn came within @p elapsed.
         *
         * The turns go round in the order that the objects were made, at the pace that copies from each once a ROUND. An object made since the last call joins at the end of the round. Call it once a frame, where no draw writes a texture.
         *
         * @param elapsed The time since the last call. A time past a ROUND counts as one ROUND, and a negative time is refused.
         */
        void touch(std::chrono::nanoseconds elapsed);

    private:
        /// Copy from the textures whose turn came within @p elapsed, at most a ROUND.
        void touchTextures(std::chrono::nanoseconds elapsed);

        /// Copy from the buffers whose turn came within @p elapsed, at most a ROUND.
        void touchBuffers(std::chrono::nanoseconds elapsed);

        /**
         * @brief The texture of the ring's own that a corner of a texture is copied into, made the first time.
         *
         * @param samples 0 for a texture that is not multisampled.
         * @param width   The corner's, in texels.
         * @param height  The corner's, in texels.
         */
        GLuint copyInto(GLenum format, uint32_t samples, uint32_t width, uint32_t height);

        /// Whether @p texture is one of the ring's own.
        bool owns(GLuint texture) const;

    private:
        std::vector<Texture>            m_corners;           ///< One for each format and size of corner.
        std::vector<MultisampleTexture> m_samples;           ///< One for each format and count of samples.
        Buffer                          m_bytes;             ///< Where copies from buffers go.
        int64_t                         m_texturesOwed = 0;  ///< The textures' turns not yet taken, as a count of textures times nanoseconds: each ROUND of it is one turn.
        int64_t                         m_buffersOwed  = 0;  ///< The buffers' turns not yet taken, counted as m_texturesOwed is.
};

} // namespace Vkm::OpenGL
