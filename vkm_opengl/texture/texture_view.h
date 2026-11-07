#pragma once

#include <cstdint>
#include <string>

#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/object.h"
#include "vkm_opengl/texture/sampling.h"

namespace Vkm::OpenGL {

class Texture;

/**
 * @brief A texture that reads another's storage: some of its levels, every layer, in its format or another of the same class, with a sampling of its own.
 *
 * An sRGB read of an RGBA8 storage a shader writes, or one level of a chain read alone while the next is written from it, which a framebuffer or an image bound to that level would make a feedback loop. The storage lives as long as the texture or a view holds it. A view made by default is none.
 */
class TextureView : public Object {
    public:
        /// No view.
        TextureView();

        /**
         * @brief Make the view.
         *
         * @param label    What a debugger shows it as, cut to what the driver takes, as Object::adopt() says.
         * @param texture  The texture whose storage it reads, one with a name.
         * @param format   How it reads it: a format GL views the texture's as, of the same size class, e.g. its own, or GL_SRGB8_ALPHA8 for GL_RGBA8.
         * @param level    The texture's level the view's level 0 is.
         * @param levels   How many levels it holds, from @p level: one or more, within the texture's.
         * @param sampling How it reads, until setSampling() sets another; its texture's own is apart.
         */
        TextureView(
            const std::string& label,
            const Texture& texture,
            GLenum format,
            uint32_t level,
            uint32_t levels,
            const Sampling& sampling = {}
        );
        ~TextureView() override = default;

        TextureView(const TextureView& other) = delete;
        TextureView& operator=(const TextureView& other) = delete;

        TextureView(TextureView && other) noexcept;
        TextureView& operator=(TextureView && other) noexcept;

        /**
         * @brief Set how it reads; nothing when it reads so already, and nothing but the keeping of it for no view.
         *
         * @param sampling How it reads from now on.
         */
        void setSampling(const Sampling& sampling);

        /**
         * @brief Bind it to a texture unit for sampling.
         *
         * @param slot The unit a shader's sampler names.
         */
        void bindSlot(uint32_t slot) const;

        /// How it reads, as made or last set.
        const Sampling& sampling() const { return m_sampling; }

    private:
        Sampling m_sampling;
};

} // namespace Vkm::OpenGL
