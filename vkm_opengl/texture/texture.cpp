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

uint32_t levelExtent(uint32_t size, uint32_t level) {
    // A shift by the type's width or more is undefined, and every level that deep is one texel.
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
    // A 3D texture's chain halves its depth too.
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
    // A cube's six faces are its layers to every call but the one that makes its storage.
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
    , m_sampling(other.m_sampling) {}

Texture& Texture::operator=(Texture && other) noexcept {
    if (this != &other) {
        Object::operator=(std::move(other));
        m_shape    = std::exchange(other.m_shape, NO_SHAPE);
        m_sampling = other.m_sampling;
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

void Texture::uploadCompressed(uint32_t level, const void* blocks, uint32_t bytes) {
    if (!VKM_GUARD(blocks != nullptr, "texture %u given no pixels to upload", id())) return;
    if (!levelHeld(level, m_shape.levels)) return;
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
