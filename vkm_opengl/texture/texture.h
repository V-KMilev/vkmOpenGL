#pragma once

#include <array>
#include <cstdint>
#include <string>

#include <glm/glm.hpp>

#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/object.h"
#include "vkm_opengl/texture/sampling.h"

namespace Vkm::OpenGL {

/**
 * @brief How many levels the whole mip chain has, down to 1x1.
 *
 * @param width  Level 0's, in texels.
 * @param height Level 0's, in texels.
 * @return The count, at least 1.
 */
uint32_t mipCount(uint32_t width, uint32_t height);

/// A texture's kind, format, size and levels.
struct TextureShape {
    GLenum   target = GL_TEXTURE_2D;  ///< GL_TEXTURE_2D, GL_TEXTURE_2D_ARRAY, GL_TEXTURE_3D, GL_TEXTURE_CUBE_MAP or GL_TEXTURE_CUBE_MAP_ARRAY.
    GLenum   format = GL_RGBA8;       ///< The sized format of the storage.
    uint32_t width  = 0;              ///< Of level 0, in texels. For a cube, the edge of a face.
    uint32_t height = 0;              ///< Of level 0, in texels. For a cube, the same as its width.
    uint32_t depth  = 1;              ///< A 3D texture's slices at level 0, an array's layers, or a cube array's cubes. 1 for a 2D texture or a cube.
    uint32_t levels = 1;              ///< 1 to the whole chain, mipCount(width, height). The chain of a 3D texture counts its depth too.
};

/**
 * @brief A rectangle in one layer of one level of a texture.
 *
 * In a block-compressed texture its offset and size are multiples of 4. Its size need not be where it ends at the level's edge.
 */
struct TextureRegion {
    uint32_t   level  = 0;       ///< Below the texture's shape().levels.
    uint32_t   layer  = 0;       ///< Below the texture's layers(level), counted as Texture::copyFrom() does. 0 for a 2D texture.
    glm::uvec2 offset = {0, 0};  ///< The first column and row, in texels of the level.
    glm::uvec2 size   = {0, 0};  ///< Columns and rows. The rectangle must end within the level.
};

/**
 * @brief A texture that a shader can sample: a 2D texture, an array, a 3D texture, a cube or a cube array.
 *
 * Its size and format never change: assign a new one instead. A whole level goes up from memory, and a rectangle from a buffer.
 *
 * A texture made by default is empty. Binding it leaves the unit with no texture, which a shader reads as black.
 */
class Texture : public Object {
    public:
        /**
         * @brief Make an empty texture, which has no level.
         *
         * Assign it a real one before any call that changes it or binds it as an image, setSampling() aside.
         */
        Texture();

        /**
         * @brief Make the texture and its storage.
         *
         * Every level is undefined until something writes it.
         *
         * @param label    The name a GPU debugger shows.
         * @param shape    At least one texel, and no more levels than the mip chain holds.
         * @param sampling How the texture is read, until setSampling() sets another.
         */
        Texture(const std::string& label, const TextureShape& shape, const Sampling& sampling = {});
        ~Texture() override = default;

        Texture(const Texture& other) = delete;
        Texture& operator=(const Texture& other) = delete;

        Texture(Texture && other) noexcept;
        Texture& operator=(Texture && other) noexcept;

        /**
         * @brief Fill a whole level with pixels, every layer, face or slice of it.
         *
         * @param level  Below shape().levels.
         * @param format GL format of @p pixels, e.g. GL_RGBA.
         * @param type   GL type of each channel of @p pixels, e.g. GL_UNSIGNED_BYTE.
         * @param pixels Layer after layer, the rows tightly packed. Never null.
         */
        void upload(uint32_t level, GLenum format, GLenum type, const void* pixels);

        /**
         * @brief Fill a rectangle of one layer of a level with pixels from a buffer.
         *
         * docs/how-it-works.md, "Objects", says why not from memory.
         *
         * @param region    All within the texture, which must not be block-compressed.
         * @param format    GL format of @p pixels, e.g. GL_RED.
         * @param type      GL type of each channel of @p pixels, e.g. GL_UNSIGNED_BYTE.
         * @param pixels    Starts at the rectangle's first texel and reaches at least to its last. Its offset is a multiple of a channel's bytes. An empty span uploads nothing.
         * @param rowLength Texels from the start of one row of @p pixels to the start of the next, at least the rectangle's width.
         */
        void uploadRegion(
            const TextureRegion& region,
            GLenum format,
            GLenum type,
            const BufferSpan& pixels,
            uint32_t rowLength
        );

        /**
         * @brief Fill a whole level of a block-compressed texture, every layer, face or slice of it.
         *
         * The format must be one of OpenGL's own, not an extension's.
         *
         * @param level  Below shape().levels.
         * @param blocks In the format of the storage, layer after layer, tightly packed. Never null.
         * @param bytes  How many bytes the blocks take. A block that the level's edge cuts counts as a whole one.
         */
        void uploadCompressed(uint32_t level, const void* blocks, uint32_t bytes);

        /**
         * @brief Fill a rectangle of one layer of a level with blocks from a buffer.
         *
         * The texture is one that uploadCompressed() takes.
         *
         * @param region All within the texture, and made of whole blocks.
         * @param blocks The rectangle's blocks and nothing else, in the format of the storage, row after row and tightly packed. A block that the level's edge cuts counts as a whole one. An empty span uploads nothing.
         */
        void uploadCompressedRegion(const TextureRegion& region, const BufferSpan& blocks);

        /// Make every smaller level from level 0, for every layer.
        void generateMipmaps();

        /**
         * @brief Fill one level with a single value.
         *
         * @param level  Below shape().levels.
         * @param format GL format of @p value, e.g. GL_RGBA or GL_DEPTH_COMPONENT.
         * @param type   GL type of each channel of @p value.
         * @param value  One texel's data. Null fills the level with zeros.
         */
        void clear(uint32_t level, GLenum format, GLenum type, const void* value);

        /**
         * @brief Copy layers of one level of @p source into this texture, texel for texel.
         *
         * A layer is an array's layer, a 3D texture's slice, a cube's face, or layer * 6 + face of a cube array.
         *
         * @param source      Of the same kind, format, width and height. Its depth may differ. It may be this texture, if the layers copied do not overlap the layers written.
         * @param level       In both textures. Below the shape().levels of each.
         * @param sourceLayer The first layer to copy.
         * @param layer       The first layer to write.
         * @param count       How many layers. Both ranges must end within their texture's layers(level).
         */
        void copyFrom(
            const Texture& source,
            uint32_t level,
            uint32_t sourceLayer,
            uint32_t layer,
            uint32_t count
        );

        /**
         * @brief Set how the texture is read.
         *
         * An empty texture only keeps the sampling.
         *
         * @param sampling How the texture is read from now on.
         */
        void setSampling(const Sampling& sampling);

        /**
         * @brief Choose what each of r, g, b and a reads.
         *
         * @param rgba For each, GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA, GL_ZERO or GL_ONE.
         */
        void setSwizzle(const std::array<GLenum, 4>& rgba);

        /**
         * @brief Bind the texture to a texture unit.
         *
         * @param slot The texture unit that the shader's sampler reads.
         */
        void bindSlot(uint32_t slot) const;

        /**
         * @brief Bind one level as an image, with every layer, face or slice of it, for a shader to read or write.
         *
         * @param unit   The image unit that the shader names.
         * @param access GL_READ_ONLY, GL_WRITE_ONLY or GL_READ_WRITE.
         * @param level  Below shape().levels.
         */
        void bindImage(uint32_t unit, GLenum access, uint32_t level = 0) const;

        /// An empty texture has a size of 0 and no levels.
        const TextureShape& shape() const { return m_shape; }

        /// How the texture is read, as made or last set.
        const Sampling& sampling() const { return m_sampling; }

        /**
         * @brief The width of a level.
         *
         * @param level Counted from 0, the largest.
         * @return In texels, at least 1. 0 for an empty texture.
         */
        uint32_t width(uint32_t level = 0) const;

        /**
         * @brief The height of a level.
         *
         * @param level Counted from 0, the largest.
         * @return In texels, at least 1. 0 for an empty texture.
         */
        uint32_t height(uint32_t level = 0) const;

        /**
         * @brief How many layers a level has: an array's layers, a cube's 6 faces, 6 for each cube of a cube array, or a 3D texture's slices, which halve with each level.
         *
         * @param level Counted from 0, the largest.
         * @return The count, at least 1. 0 for an empty texture.
         */
        uint32_t layers(uint32_t level = 0) const;

    private:
        static constexpr TextureShape NO_SHAPE = {GL_TEXTURE_2D, GL_RGBA8, 0, 0, 1, 0};  ///< It has no level, so a call that names one does nothing.

    private:
        /// Once, before the first rectangle, have the GPU write where @p region begins, so that a driver does not lay the texture out for the CPU (docs/how-it-works.md, "Objects").
        void settle(const TextureRegion& region);

    private:
        TextureShape m_shape = NO_SHAPE;
        Sampling     m_sampling;
        bool         m_settled = false;  ///< Whether settle() has run.
};

} // namespace Vkm::OpenGL
