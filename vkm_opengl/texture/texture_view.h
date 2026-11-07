#pragma once

#include <cstdint>
#include <string>

#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/object.h"
#include "vkm_opengl/texture/sampling.h"

namespace Vkm::OpenGL {

class Texture;

/**
 * @brief A texture that reads some levels of another one, every layer of them, in the same format or another, with a sampling of its own.
 *
 * The storage lives as long as the texture or any view of it does. Do not read a level through a view while it is bound to a framebuffer or as an image.
 */
class TextureView : public Object {
    public:
        /// Make an empty view.
        TextureView();

        /**
         * @brief Make the view.
         *
         * @param label    The name a GPU debugger shows.
         * @param texture  The texture whose storage the view reads. Not an empty one.
         * @param format   The texture's own, or another that GL allows for it, e.g. GL_SRGB8_ALPHA8 for GL_RGBA8.
         * @param level    The texture's level that is the view's level 0.
         * @param levels   How many levels from @p level on: one or more, within the texture's.
         * @param sampling How the view is read, until setSampling() sets another. The texture keeps its own.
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
         * @brief Set how the view is read.
         *
         * An empty view only keeps the sampling.
         *
         * @param sampling How the view is read from now on.
         */
        void setSampling(const Sampling& sampling);

        /**
         * @brief Bind the view to a texture unit.
         *
         * @param slot The texture unit that the shader's sampler reads.
         */
        void bindSlot(uint32_t slot) const;

        /// How the view is read, as made or last set.
        const Sampling& sampling() const { return m_sampling; }

    private:
        Sampling m_sampling;
};

} // namespace Vkm::OpenGL
