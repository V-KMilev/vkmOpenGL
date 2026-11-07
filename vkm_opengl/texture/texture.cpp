#define VKM_LOG_CATEGORY "TEXTURE"

#include "vkm_opengl/texture/texture.h"

#include <algorithm>
#include <limits>
#include <utility>

#include "vkm_log/assert.h"

#include "vkm_opengl/detail/error_handle.h"
#include "vkm_opengl/detail/range.h"
#include "vkm_opengl/detail/sampling.h"
#include "vkm_opengl/detail/state.h"
#include "vkm_opengl/detail/texture.h"

namespace Vkm::OpenGL {

namespace {

constexpr uint32_t BLOCK_SIDE = 4;  ///< In texels, for every format that blockBytes() lists.

uint32_t levelExtent(uint32_t size, uint32_t level) {
    // A shift by the type's width or more is undefined.
    const uint32_t shifted = level < std::numeric_limits<uint32_t>::digits ? size >> level : 0;
    return size == 0 ? 0 : std::max(shifted, 1u);
}

bool sampledKind(GLenum target) {
    switch (target) {
        case GL_TEXTURE_2D:
        case GL_TEXTURE_2D_ARRAY:
        case GL_TEXTURE_3D:
        case GL_TEXTURE_CUBE_MAP:
        case GL_TEXTURE_CUBE_MAP_ARRAY: return true;
        default:                        return false;
    }
}

[[nodiscard]] bool shapeHeld(const TextureShape& shape, const std::string& label) {
    const GLenum target = shape.target;
    const bool cube     = target == GL_TEXTURE_CUBE_MAP || target == GL_TEXTURE_CUBE_MAP_ARRAY;
    // The mip chain of a 3D texture halves its depth too.
    const uint32_t across = target == GL_TEXTURE_3D ? std::max(shape.width, shape.depth) : shape.width;
    const uint32_t chain  = mipCount(across, shape.height);
    return VKM_GUARD(
            sampledKind(target),
            "texture '%s' of kind 0x%x, which no Texture is",
            label.c_str(),
            target
        )
        && VKM_GUARD(
            shape.width > 0 && shape.height > 0 && shape.depth > 0,
            "a %ux%ux%u texture '%s' has no texel to store",
            shape.width,
            shape.height,
            shape.depth,
            label.c_str()
        )
        && VKM_GUARD(
            (target != GL_TEXTURE_2D && target != GL_TEXTURE_CUBE_MAP) || shape.depth == 1,
            "a 2D texture or a cube '%s' %u deep",
            label.c_str(),
            shape.depth
        )
        && VKM_GUARD(
            !cube || shape.width == shape.height,
            "a cube '%s' of %ux%u faces",
            label.c_str(),
            shape.width,
            shape.height
        )
        && VKM_GUARD(
            shape.levels > 0 && shape.levels <= chain,
            "%u levels of texture '%s', whose chain holds 1 to %u",
            shape.levels,
            label.c_str(),
            chain
        );
}

/// The bytes of one block of a block-compressed format of GL 4.5, or 0 for a format that stores texels. Not asked of GL, because some drivers answer glGetInternalformativ in bits or for a block of another width.
uint32_t blockBytes(GLenum format) {
    switch (format) {
        case GL_COMPRESSED_RED_RGTC1:
        case GL_COMPRESSED_SIGNED_RED_RGTC1:
        case GL_COMPRESSED_R11_EAC:
        case GL_COMPRESSED_SIGNED_R11_EAC:
        case GL_COMPRESSED_RGB8_ETC2:
        case GL_COMPRESSED_SRGB8_ETC2:
        case GL_COMPRESSED_RGB8_PUNCHTHROUGH_ALPHA1_ETC2:
        case GL_COMPRESSED_SRGB8_PUNCHTHROUGH_ALPHA1_ETC2: return 8;
        case GL_COMPRESSED_RG_RGTC2:
        case GL_COMPRESSED_SIGNED_RG_RGTC2:
        case GL_COMPRESSED_RGBA_BPTC_UNORM:
        case GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM:
        case GL_COMPRESSED_RGB_BPTC_SIGNED_FLOAT:
        case GL_COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT:
        case GL_COMPRESSED_RG11_EAC:
        case GL_COMPRESSED_SIGNED_RG11_EAC:
        case GL_COMPRESSED_RGBA8_ETC2_EAC:
        case GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC:          return 16;
        default:                                           return 0;
    }
}

/// Whether the rectangle lies within one of the texture's levels and one of its layers.
[[nodiscard]] bool regionHeld(const Texture& texture, const TextureRegion& region) {
    const uint32_t   level  = region.level;
    const glm::uvec2 offset = region.offset;
    const glm::uvec2 size   = region.size;
    const uint32_t   width  = texture.width(level);
    const uint32_t   height = texture.height(level);
    return levelHeld(level, texture.shape().levels)
        && layerHeld(region.layer, texture.layers(level))
        && VKM_GUARD(
            fits(offset.x, size.x, width) && fits(offset.y, size.y, height),
            "a %ux%u rectangle at %u, %u of a %ux%u level",
            size.x,
            size.y,
            offset.x,
            offset.y,
            width,
            height
        );
}

/// Whether @p count texels from @p first are whole blocks, along a side of a level @p size texels long. Only the level's edge may cut the last.
bool wholeBlocks(uint32_t first, uint32_t count, uint32_t size) {
    return first % BLOCK_SIDE == 0 && (count % BLOCK_SIDE == 0 || first + count == size);
}

/// Whether the texture stores blocks, and @p bytes is what those of a rectangle of @p size texels take, @p layers deep.
[[nodiscard]] bool blocksHeld(const Texture& texture, glm::uvec2 size, uint32_t layers, uint32_t bytes) {
    const uint32_t block  = blockBytes(texture.shape().format);
    const uint64_t across = (uint64_t{size.x} + BLOCK_SIDE - 1) / BLOCK_SIDE;
    const uint64_t down   = (uint64_t{size.y} + BLOCK_SIDE - 1) / BLOCK_SIDE;
    const uint64_t taken  = across * down * layers * block;
    return VKM_GUARD(
            block != 0,
            "blocks given to texture %u, of 0x%x, which stores none",
            texture.id(),
            texture.shape().format
        )
        && VKM_GUARD(
            bytes == taken,
            "%u bytes given to texture %u for a %ux%u rectangle, %u deep, whose blocks take %llu",
            bytes,
            texture.id(),
            size.x,
            size.y,
            layers,
            static_cast<unsigned long long>(taken)
        );
}

/// Whether the span holds a rectangle of @p size, with its rows @p rowLength texels apart, and starts at an offset that GL takes.
[[nodiscard]] bool texelsHeld(
    const BufferSpan& pixels,
    glm::uvec2 size,
    uint32_t rowLength,
    GLenum format,
    GLenum type
) {
    const bool     none   = size.x == 0 || size.y == 0;
    const uint64_t texels = none ? 0 : uint64_t{size.y - 1} * rowLength + size.x;
    const uint64_t taken  = texels * pixelBytes(format, type);
    const uint32_t datum  = datumBytes(type);
    return VKM_GUARD(
            rowLength >= size.x,
            "rows %u texels apart read for a rectangle %u wide",
            rowLength,
            size.x
        )
        && VKM_GUARD(
            taken <= pixels.bytes,
            "%u bytes given for a %ux%u rectangle, whose rows %u texels apart take %llu",
            pixels.bytes,
            size.x,
            size.y,
            rowLength,
            static_cast<unsigned long long>(taken)
        )
        && VKM_GUARD(
            datum == 0 || pixels.offset % datum == 0,
            "pixels given from byte %u of a buffer, no multiple of the %u each channel takes",
            pixels.offset,
            datum
        );
}

/// Calls @p fill with the place that GL reads the span's bytes from. The buffer is unbound again, because an upload from memory needs none bound.
template <typename Fill>
void unpackFrom(const BufferSpan& span, const Fill& fill) {
    VKM_OPENGL_CHECK(glBindBuffer(GL_PIXEL_UNPACK_BUFFER, span.buffer));
    fill(reinterpret_cast<const void*>(uintptr_t{span.offset}));
    VKM_OPENGL_CHECK(glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0));
}

bool swizzles(GLenum channel) {
    switch (channel) {
        case GL_RED:
        case GL_GREEN:
        case GL_BLUE:
        case GL_ALPHA:
        case GL_ZERO:
        case GL_ONE: return true;
        default:     return false;
    }
}

} // namespace

bool levelHeld(uint32_t level, uint32_t levels) {
    return VKM_GUARD(level < levels, "level %u of a texture with %u levels", level, levels);
}

bool layerHeld(uint32_t layer, uint32_t layers) {
    return VKM_GUARD(layer < layers, "layer %u of a level with %u layers", layer, layers);
}

uint32_t datumBytes(GLenum type) {
    switch (type) {
        case GL_UNSIGNED_BYTE: case GL_BYTE: return 1;
        case GL_UNSIGNED_SHORT: case GL_SHORT: case GL_HALF_FLOAT: return 2;
        case GL_UNSIGNED_INT: case GL_INT: case GL_FLOAT:
        case GL_UNSIGNED_INT_24_8: case GL_UNSIGNED_INT_10F_11F_11F_REV: case GL_UNSIGNED_INT_2_10_10_10_REV:
        case GL_UNSIGNED_INT_8_8_8_8: case GL_UNSIGNED_INT_8_8_8_8_REV: return 4;
        default: return 0;
    }
}

uint32_t pixelBytes(GLenum format, GLenum type) {
    uint32_t channels = 0;
    switch (format) {
        case GL_RED: case GL_GREEN: case GL_BLUE: case GL_ALPHA: case GL_RED_INTEGER:
        case GL_DEPTH_COMPONENT: case GL_STENCIL_INDEX: case GL_DEPTH_STENCIL: channels = 1; break;
        case GL_RG: case GL_RG_INTEGER: channels = 2; break;
        case GL_RGB: case GL_BGR: case GL_RGB_INTEGER: channels = 3; break;
        case GL_RGBA: case GL_BGRA: case GL_RGBA_INTEGER: channels = 4; break;
        default: return 0;
    }
    switch (type) {
        // A packed type holds a whole pixel in one word.
        case GL_UNSIGNED_INT_24_8: case GL_UNSIGNED_INT_10F_11F_11F_REV: case GL_UNSIGNED_INT_2_10_10_10_REV:
        case GL_UNSIGNED_INT_8_8_8_8: case GL_UNSIGNED_INT_8_8_8_8_REV: return datumBytes(type);
        default: return channels * datumBytes(type);
    }
}

uint32_t mipCount(uint32_t width, uint32_t height) {
    uint32_t levels = 1;
    for (uint32_t edge = std::max(width, height); edge > 1; edge >>= 1) ++levels;
    return levels;
}

Texture::Texture() : Object(Kind::Texture) {}

Texture::Texture(const std::string& label, const TextureShape& shape, const Sampling& sampling)
    : Object(Kind::Texture)
{
    if (!shapeHeld(shape, label) || !samplingHeld(sampling)) return;
    GLuint name = 0;
    VKM_OPENGL_CHECK(glCreateTextures(shape.target, 1, &name));
    if (!adopt(name, label)) return;
    m_shape    = shape;
    m_sampling = sampling;
    const auto levels = static_cast<GLsizei>(shape.levels);
    const auto width  = static_cast<GLsizei>(shape.width);
    const auto height = static_cast<GLsizei>(shape.height);
    // The call that makes a cube's storage does not count its faces as layers. Every other call does.
    if (shape.target == GL_TEXTURE_2D || shape.target == GL_TEXTURE_CUBE_MAP) {
        VKM_OPENGL_CHECK(glTextureStorage2D(name, levels, shape.format, width, height));
    } else {
        const auto layered = static_cast<GLsizei>(layers(0));
        VKM_OPENGL_CHECK(glTextureStorage3D(name, levels, shape.format, width, height, layered));
    }
    applySampling(Kind::Texture, name, sampling);
}

Texture::Texture(Texture && other) noexcept
    : Object(std::move(other))
    , m_shape(std::exchange(other.m_shape, NO_SHAPE))
    , m_sampling(other.m_sampling)
    , m_settled(other.m_settled) {}

Texture& Texture::operator=(Texture && other) noexcept {
    if (this != &other) {
        Object::operator=(std::move(other));
        m_shape    = std::exchange(other.m_shape, NO_SHAPE);
        m_sampling = other.m_sampling;
        m_settled  = other.m_settled;
    }
    return *this;
}

void Texture::upload(uint32_t level, GLenum format, GLenum type, const void* pixels) {
    if (!VKM_GUARD(pixels != nullptr, "texture %u given no pixels to upload", id())) return;
    if (!levelHeld(level, m_shape.levels)) return;
    const auto at     = static_cast<GLint>(level);
    const auto across = static_cast<GLsizei>(width(level));
    const auto down   = static_cast<GLsizei>(height(level));
    if (m_shape.target == GL_TEXTURE_2D) {
        VKM_OPENGL_CHECK(glTextureSubImage2D(id(), at, 0, 0, across, down, format, type, pixels));
        return;
    }
    const auto deep = static_cast<GLsizei>(layers(level));
    VKM_OPENGL_CHECK(glTextureSubImage3D(id(), at, 0, 0, 0, across, down, deep, format, type, pixels));
}

void Texture::uploadRegion(
    const TextureRegion& region,
    GLenum format,
    GLenum type,
    const BufferSpan& pixels,
    uint32_t rowLength
) {
    if (!pixels) return;
    const bool held = VKM_GUARD(
            blockBytes(m_shape.format) == 0,
            "pixels given to a rectangle of texture %u, of 0x%x, which stores blocks",
            id(),
            m_shape.format
        )
        && regionHeld(*this, region)
        && texelsHeld(pixels, region.size, rowLength, format, type);
    if (!held) return;
    settle(region);
    const auto at     = static_cast<GLint>(region.level);
    const auto column = static_cast<GLint>(region.offset.x);
    const auto row    = static_cast<GLint>(region.offset.y);
    const auto across = static_cast<GLsizei>(region.size.x);
    const auto down   = static_cast<GLsizei>(region.size.y);
    // Every other upload needs rows as long as what it fills, so the length is set for this call alone.
    const bool longer = rowLength != region.size.x;
    if (longer) VKM_OPENGL_CHECK(glPixelStorei(GL_UNPACK_ROW_LENGTH, static_cast<GLint>(rowLength)));
    unpackFrom(pixels, [&](const void* from) {
        if (m_shape.target == GL_TEXTURE_2D) {
            VKM_OPENGL_CHECK(glTextureSubImage2D(id(), at, column, row, across, down, format, type, from));
            return;
        }
        const auto z = static_cast<GLint>(region.layer);
        VKM_OPENGL_CHECK(
            glTextureSubImage3D(id(), at, column, row, z, across, down, 1, format, type, from)
        );
    });
    if (longer) VKM_OPENGL_CHECK(glPixelStorei(GL_UNPACK_ROW_LENGTH, 0));
}

void Texture::uploadCompressed(uint32_t level, const void* blocks, uint32_t bytes) {
    if (!VKM_GUARD(blocks != nullptr, "texture %u given no pixels to upload", id())) return;
    if (!levelHeld(level, m_shape.levels)) return;
    if (!blocksHeld(*this, {width(level), height(level)}, layers(level), bytes)) return;
    const auto at     = static_cast<GLint>(level);
    const auto across = static_cast<GLsizei>(width(level));
    const auto down   = static_cast<GLsizei>(height(level));
    const auto size   = static_cast<GLsizei>(bytes);
    const GLenum format = m_shape.format;
    if (m_shape.target == GL_TEXTURE_2D) {
        VKM_OPENGL_CHECK(glCompressedTextureSubImage2D(id(), at, 0, 0, across, down, format, size, blocks));
        return;
    }
    const auto deep = static_cast<GLsizei>(layers(level));
    VKM_OPENGL_CHECK(
        glCompressedTextureSubImage3D(id(), at, 0, 0, 0, across, down, deep, format, size, blocks)
    );
}

void Texture::uploadCompressedRegion(const TextureRegion& region, const BufferSpan& blocks) {
    if (!blocks) return;
    const uint32_t wide = width(region.level);
    const uint32_t tall = height(region.level);
    const bool held = regionHeld(*this, region)
        && blocksHeld(*this, region.size, 1, blocks.bytes)
        && VKM_GUARD(
            wholeBlocks(region.offset.x, region.size.x, wide)
                && wholeBlocks(region.offset.y, region.size.y, tall),
            "a %ux%u rectangle at %u, %u of a %ux%u level, which is not whole blocks",
            region.size.x,
            region.size.y,
            region.offset.x,
            region.offset.y,
            wide,
            tall
        );
    if (!held) return;
    settle(region);
    const auto at     = static_cast<GLint>(region.level);
    const auto column = static_cast<GLint>(region.offset.x);
    const auto row    = static_cast<GLint>(region.offset.y);
    const auto across = static_cast<GLsizei>(region.size.x);
    const auto down   = static_cast<GLsizei>(region.size.y);
    const auto size   = static_cast<GLsizei>(blocks.bytes);
    const GLenum format = m_shape.format;
    unpackFrom(blocks, [&](const void* from) {
        if (m_shape.target == GL_TEXTURE_2D) {
            VKM_OPENGL_CHECK(
                glCompressedTextureSubImage2D(id(), at, column, row, across, down, format, size, from)
            );
            return;
        }
        const auto z = static_cast<GLint>(region.layer);
        VKM_OPENGL_CHECK(
            glCompressedTextureSubImage3D(id(), at, column, row, z, across, down, 1, format, size, from)
        );
    });
}

void Texture::settle(const TextureRegion& region) {
    if (m_settled || region.size.x == 0 || region.size.y == 0) return;
    m_settled = true;
    // These texels are undefined, and the upload then writes over them.
    const uint32_t across = std::min(region.size.x, BLOCK_SIDE);
    const uint32_t down   = std::min(region.size.y, BLOCK_SIDE);
    const Texture blank("blank", {GL_TEXTURE_2D, m_shape.format, across, down});
    VKM_OPENGL_CHECK(glCopyImageSubData(
        blank.id(),
        GL_TEXTURE_2D,
        0,
        0,
        0,
        0,
        id(),
        m_shape.target,
        static_cast<GLint>(region.level),
        static_cast<GLint>(region.offset.x),
        static_cast<GLint>(region.offset.y),
        static_cast<GLint>(region.layer),
        static_cast<GLsizei>(across),
        static_cast<GLsizei>(down),
        1
    ));
}

void Texture::generateMipmaps() {
    if (!named(__func__)) return;
    VKM_OPENGL_CHECK(glGenerateTextureMipmap(id()));
}

void Texture::clear(uint32_t level, GLenum format, GLenum type, const void* value) {
    if (!levelHeld(level, m_shape.levels)) return;
    VKM_OPENGL_CHECK(glClearTexImage(id(), static_cast<GLint>(level), format, type, value));
}

void Texture::copyFrom(
    const Texture& source,
    uint32_t level,
    uint32_t sourceLayer,
    uint32_t layer,
    uint32_t count
) {
    const TextureShape& given = source.m_shape;
    const bool alike = given.target == m_shape.target && given.format == m_shape.format
        && given.width == m_shape.width && given.height == m_shape.height;
    const bool held = VKM_GUARD(
            alike,
            "a copy from a 0x%x texture of 0x%x, %ux%u, to a 0x%x one of 0x%x, %ux%u",
            given.target,
            given.format,
            given.width,
            given.height,
            m_shape.target,
            m_shape.format,
            m_shape.width,
            m_shape.height
        )
        && VKM_GUARD(
            level < given.levels && level < m_shape.levels,
            "level %u copied between textures with %u and %u levels",
            level,
            given.levels,
            m_shape.levels
        )
        && VKM_GUARD(
            fits(sourceLayer, count, source.layers(level)) && fits(layer, count, layers(level)),
            "%u layers copied from layer %u of %u to layer %u of %u",
            count,
            sourceLayer,
            source.layers(level),
            layer,
            layers(level)
        )
        && VKM_GUARD(
            &source != this || sourceLayer + count <= layer || layer + count <= sourceLayer,
            "%u layers of texture %u copied over themselves, from layer %u to layer %u",
            count,
            id(),
            sourceLayer,
            layer
        );
    if (!held) return;
    const auto at = static_cast<GLint>(level);
    VKM_OPENGL_CHECK(glCopyImageSubData(
        source.id(),
        source.m_shape.target,
        at,
        0,
        0,
        static_cast<GLint>(sourceLayer),
        id(),
        m_shape.target,
        at,
        0,
        0,
        static_cast<GLint>(layer),
        static_cast<GLsizei>(width(level)),
        static_cast<GLsizei>(height(level)),
        static_cast<GLsizei>(count)
    ));
}

void Texture::setSampling(const Sampling& sampling) {
    if (!samplingHeld(sampling) || sampling == m_sampling) return;
    m_sampling = sampling;
    if (id() != 0) applySampling(Kind::Texture, id(), sampling);
}

void Texture::setSwizzle(const std::array<GLenum, 4>& rgba) {
    if (!named(__func__)) return;
    const bool held = VKM_GUARD(
        std::all_of(rgba.begin(), rgba.end(), swizzles),
        "a swizzle of 0x%x, 0x%x, 0x%x, 0x%x: not each a channel, GL_ZERO or GL_ONE",
        rgba[0],
        rgba[1],
        rgba[2],
        rgba[3]
    );
    if (!held) return;
    const GLint read[4] = {
        static_cast<GLint>(rgba[0]),
        static_cast<GLint>(rgba[1]),
        static_cast<GLint>(rgba[2]),
        static_cast<GLint>(rgba[3]),
    };
    VKM_OPENGL_CHECK(glTextureParameteriv(id(), GL_TEXTURE_SWIZZLE_RGBA, read));
}

void Texture::bindSlot(uint32_t slot) const {
    bindTextureUnit(slot, id());
}

void Texture::bindImage(uint32_t unit, GLenum access, uint32_t level) const {
    const bool accessed = access == GL_READ_ONLY || access == GL_WRITE_ONLY || access == GL_READ_WRITE;
    if (!VKM_GUARD(accessed, "an image bound for access 0x%x, not a read, a write or both", access)) return;
    if (!levelHeld(level, m_shape.levels)) return;
    const auto at = static_cast<GLint>(level);
    const GLboolean layered = m_shape.target == GL_TEXTURE_2D ? GL_FALSE : GL_TRUE;
    VKM_OPENGL_CHECK(glBindImageTexture(unit, id(), at, layered, 0, access, m_shape.format));
}

uint32_t Texture::width(uint32_t level) const {
    return levelExtent(m_shape.width, level);
}

uint32_t Texture::height(uint32_t level) const {
    return levelExtent(m_shape.height, level);
}

uint32_t Texture::layers(uint32_t level) const {
    if (m_shape.width == 0) return 0;
    switch (m_shape.target) {
        case GL_TEXTURE_3D:             return levelExtent(m_shape.depth, level);
        case GL_TEXTURE_2D_ARRAY:       return m_shape.depth;
        case GL_TEXTURE_CUBE_MAP:       return 6;
        case GL_TEXTURE_CUBE_MAP_ARRAY: return 6 * m_shape.depth;
        default:                        return 1;
    }
}

} // namespace Vkm::OpenGL
