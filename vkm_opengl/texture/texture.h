#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/object.h"
#include "vkm_opengl/texture/sampling.h"

namespace Vkm::OpenGL {

/**
 * @brief How many levels a mip chain from @p width x @p height down to 1x1 holds.
 *
 * @param width  Level 0's width, in texels.
 * @param height Level 0's height, in texels.
 * @return At least 1.
 */
uint32_t mipCount(uint32_t width, uint32_t height);

/// What a texture's storage is, fixed when it is made: its kind, format, size and levels.
struct TextureShape {
    GLenum   target = GL_TEXTURE_2D;  ///< GL_TEXTURE_2D, GL_TEXTURE_2D_ARRAY, GL_TEXTURE_3D, GL_TEXTURE_CUBE_MAP or GL_TEXTURE_CUBE_MAP_ARRAY; a multisampled one is a MultisampleTexture.
    GLenum   format = GL_RGBA8;       ///< The storage's sized format.
    uint32_t width  = 0;              ///< Level 0's, in texels: a cube face's edge.
    uint32_t height = 0;              ///< Level 0's, in texels: a cube's, its width.
    uint32_t depth  = 1;              ///< A 3D texture's slices at level 0, an array's layers or a cube array's cubes; 1 for a 2D texture or a cube.
    uint32_t levels = 1;              ///< Mip levels, 1 to the whole chain's: mipCount(width, height), with a 3D texture's depth counted too.
};

/**
 * @brief An OpenGL texture of any of the five kinds a shader samples, with immutable storage: made whole by its constructor, edited through direct state access, so no edit disturbs what is bound.
 *
 * A texture made by default is none: it binds nothing, and a shader reading its unit reads black. To give one another size or format, assign it a new one. Pixels are uploaded a level at a time, every layer, face or slice of it at once, as the caller has decoded them, rows tightly packed (load()).
 */
class Texture : public Object {
    public:
        /// No texture: it holds no level, and to fill, copy into, build mipmaps of, swizzle or bind as an image, assign it a made one.
        Texture();

        /**
         * @brief Make the texture and its storage, every level undefined until uploaded, cleared, drawn or written.
         *
         * @param label    What a debugger shows it as, cut to what the driver takes, as Object::adopt() says.
         * @param shape    Its kind, format, size and levels; a size of at least a texel, levels its chain holds.
         * @param sampling How it reads, until setSampling() sets another.
         */
        Texture(const std::string& label, const TextureShape& shape, const Sampling& sampling = {});
        ~Texture() override = default;

        Texture(const Texture& other) = delete;
        Texture& operator=(const Texture& other) = delete;

        Texture(Texture && other) noexcept;
        Texture& operator=(Texture && other) noexcept;

        /**
         * @brief Fill one level, every layer, face or slice of it, with pixels.
         *
         * @param level  The level, below shape().levels.
         * @param format GL format of @p pixels, e.g. GL_RGBA.
         * @param type   GL type of their channels, e.g. GL_UNSIGNED_BYTE.
         * @param pixels The level's texels, layer after layer, each tightly packed at the level's size; never null.
         */
        void upload(uint32_t level, GLenum format, GLenum type, const void* pixels);

        /**
         * @brief Fill one level of a block-compressed texture, every layer, face or slice of it.
         *
         * @param level  The level, below shape().levels.
         * @param blocks Its blocks, in the storage's format; never null.
         * @param bytes  How many bytes they take.
         */
        void uploadCompressed(uint32_t level, const void* blocks, uint32_t bytes);

        /// Build every level below 0 from level 0, for every layer.
        void generateMipmaps();

        /**
         * @brief Fill one level with a single value.
         *
         * @param level  Below shape().levels.
         * @param format GL format of @p value, e.g. GL_RGBA or GL_DEPTH_COMPONENT.
         * @param type   GL type of each of its channels.
         * @param value  One texel's worth; null clears to zero.
         */
        void clear(uint32_t level, GLenum format, GLenum type, const void* value);

        /**
         * @brief Copy @p count layers of one level of @p source over this texture's, texel for texel.
         *
         * No framebuffer is involved: a texture first attached to one may be laid out again whole on the spot, which stalls the CPU for as long as that takes. A layer is an array's layer, a 3D texture's slice, or a cube's face: layer * 6 + face of a cube array.
         *
         * @param source      A texture of the same kind, format and size; may be this one, the layers copied apart from those written.
         * @param level       The level, in both, below either's shape().levels.
         * @param sourceLayer The first layer copied.
         * @param layer       The first layer written.
         * @param count       How many layers, from each first, within each texture's layers(level).
         */
        void copyFrom(
            const Texture& source,
            uint32_t level,
            uint32_t sourceLayer,
            uint32_t layer,
            uint32_t count
        );

        /**
         * @brief Set how it reads; nothing when it reads so already, and nothing but the keeping of it for no texture.
         *
         * @param sampling How it reads from now on.
         */
        void setSampling(const Sampling& sampling);

        /**
         * @brief Choose which channel each of r, g, b and a reads.
         *
         * @param rgba GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA, GL_ZERO or GL_ONE for each.
         */
        void setSwizzle(const std::array<GLenum, 4>& rgba);

        /**
         * @brief Bind it to a texture unit for sampling.
         *
         * @param slot The unit a shader's sampler names.
         */
        void bindSlot(uint32_t slot) const;

        /**
         * @brief Bind one level as an image, in the storage's format, for a shader to read or write: every layer, face or slice of it, but for a 2D texture's.
         *
         * @param unit   Image unit the shader names.
         * @param access GL_READ_ONLY, GL_WRITE_ONLY or GL_READ_WRITE.
         * @param level  Below shape().levels.
         */
        void bindImage(uint32_t unit, GLenum access, uint32_t level = 0) const;

        /// Its kind, format, size and levels; a size of 0 and no levels for no texture.
        const TextureShape& shape() const { return m_shape; }

        /// How it reads, as made or last set.
        const Sampling& sampling() const { return m_sampling; }

        /**
         * @brief A level's width.
         *
         * @param level Counted from 0, the largest.
         * @return In texels, at least 1; 0 for no texture.
         */
        uint32_t width(uint32_t level = 0) const;

        /**
         * @brief A level's height.
         *
         * @param level Counted from 0, the largest.
         * @return In texels, at least 1; 0 for no texture.
         */
        uint32_t height(uint32_t level = 0) const;

        /**
         * @brief How many layers a level holds: a 3D texture's slices, halving with each level; an array's layers; a cube's six faces, or six a cube of an array; 1 for a 2D texture.
         *
         * @param level Counted from 0, the largest.
         * @return At least 1; 0 for no texture.
         */
        uint32_t layers(uint32_t level = 0) const;

    private:
        static constexpr TextureShape NO_SHAPE = {GL_TEXTURE_2D, GL_RGBA8, 0, 0, 1, 0};  ///< No texture's: no level, so a call naming one does nothing.

    private:
        TextureShape m_shape = NO_SHAPE;
        Sampling     m_sampling;
};

} // namespace Vkm::OpenGL
