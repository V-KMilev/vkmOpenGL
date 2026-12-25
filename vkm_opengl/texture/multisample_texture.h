#pragma once

#include <cstdint>
#include <string>

#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/object.h"

namespace Vkm::OpenGL {

/**
 * @brief A multisampled 2D texture: a framebuffer draws into it, and a shader reads it one sample at a time through a `sampler2DMS`.
 *
 * Its sample locations are fixed. To change its size, assign a new one.
 */
class MultisampleTexture : public Object {
    public:
        /// Make an empty texture.
        MultisampleTexture();

        /**
         * @brief Make the texture and its storage.
         *
         * @param label   The name a GPU debugger shows.
         * @param format  The sized format of the storage.
         * @param width   In texels, more than zero.
         * @param height  In texels, more than zero.
         * @param samples For each texel, from 1 to the most that the driver takes for @p format (its GL_SAMPLES).
         */
        MultisampleTexture(
            const std::string& label,
            GLenum format,
            uint32_t width,
            uint32_t height,
            uint32_t samples
        );
        ~MultisampleTexture() override = default;

        MultisampleTexture(const MultisampleTexture& other) = delete;
        MultisampleTexture& operator=(const MultisampleTexture& other) = delete;

        MultisampleTexture(MultisampleTexture && other) noexcept;
        MultisampleTexture& operator=(MultisampleTexture && other) noexcept;

        /**
         * @brief Bind the texture to a texture unit.
         *
         * @param slot The texture unit that the shader's `sampler2DMS` reads.
         */
        void bindSlot(uint32_t slot) const;

        /**
         * @brief The sized format of the storage.
         *
         * GL_NONE for an empty texture.
         */
        GLenum format() const { return m_format; }

        /**
         * @brief In texels.
         *
         * 0 for an empty texture.
         */
        uint32_t width() const { return m_width; }

        /**
         * @brief In texels.
         *
         * 0 for an empty texture.
         */
        uint32_t height() const { return m_height; }

        /**
         * @brief For each texel.
         *
         * 0 for an empty texture.
         */
        uint32_t samples() const { return m_samples; }

    private:
        GLenum   m_format  = GL_NONE;
        uint32_t m_width   = 0;
        uint32_t m_height  = 0;
        uint32_t m_samples = 0;
};

} // namespace Vkm::OpenGL
