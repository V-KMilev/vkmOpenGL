#pragma once

#include <cstdint>
#include <string>

#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/object.h"

namespace Vkm::OpenGL {

/**
 * @brief A multisampled 2D texture: a framebuffer draws into it, and a shader reads it a sample at a time through a `sampler2DMS`.
 *
 * GL takes no pixels, no mip chain and no filter for such a texture, so it has none of those to call: storage, a per-sample read and an attachment are what a renderer asks of it. Its sample locations are fixed, as every attachment of one framebuffer must agree on them. A texture made by default is none; to give one another size, assign it a new one.
 */
class MultisampleTexture : public Object {
    public:
        /// No texture.
        MultisampleTexture();

        /**
         * @brief Make the texture and its storage.
         *
         * @param label   What a debugger shows it as, cut to what the driver takes, as Object::adopt() says.
         * @param format  The storage's sized format.
         * @param width   In texels; more than zero.
         * @param height  In texels; more than zero.
         * @param samples Samples a texel: from 1 to the most the driver takes for @p format, its GL_SAMPLES.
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
         * @brief Bind it to a texture unit, for a shader to read a sample at a time.
         *
         * @param slot The unit a shader's `sampler2DMS` names.
         */
        void bindSlot(uint32_t slot) const;

        /// The storage's sized format.
        GLenum format() const { return m_format; }

        /// In texels; 0 for no texture.
        uint32_t width() const { return m_width; }

        /// In texels; 0 for no texture.
        uint32_t height() const { return m_height; }

        /// Samples a texel; 0 for no texture.
        uint32_t samples() const { return m_samples; }

    private:
        GLenum   m_format  = GL_NONE;
        uint32_t m_width   = 0;
        uint32_t m_height  = 0;
        uint32_t m_samples = 0;
};

} // namespace Vkm::OpenGL
