#pragma once

#include "vkm_opengl/core/gl.h"

namespace Vkm::OpenGL {

/**
 * @brief How a texture, a view or a sampler reads: the one way to say it, in GL's own values.
 *
 * A depth texture read through a `sampler2DShadow` with a comparison returns the filtered fraction of texels that passed it rather than a depth. A Sampler bound beside a texture holds its own, so the same depth texture can be read both ways at once, from two units.
 */
struct Sampling {
    GLenum wrapS         = GL_CLAMP_TO_EDGE;  ///< Across, past 0 and 1: GL_REPEAT, GL_MIRRORED_REPEAT, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_BORDER or GL_MIRROR_CLAMP_TO_EDGE.
    GLenum wrapT         = GL_CLAMP_TO_EDGE;  ///< Down, past 0 and 1, likewise.
    GLenum wrapR         = GL_CLAMP_TO_EDGE;  ///< In depth, past 0 and 1, likewise: a 3D texture's, or a cube sampler's.
    GLenum minFilter     = GL_LINEAR;         ///< Read shrunk: GL_NEAREST or GL_LINEAR within level 0, or a GL_*_MIPMAP_* filter across the mip chain.
    GLenum magFilter     = GL_LINEAR;         ///< Read enlarged: GL_NEAREST or GL_LINEAR.
    float  maxAnisotropy = 1.0f;              ///< The degree asked for, finite, 1 none: applied clamped to 1 to maxSupportedAnisotropy(), and none for a filter that reads level 0 alone.
    GLenum compare       = GL_NONE;           ///< What a read compares: GL_NONE, the stored value read; or a function from GL_NEVER to GL_ALWAYS a reference passes against it, as a shadow map's GL_LEQUAL.

    /// Whether @p other reads alike: what a set of the same skips.
    bool operator==(const Sampling& other) const;
    bool operator!=(const Sampling& other) const { return !(*this == other); }
};

/**
 * @brief The highest degree of anisotropic filtering this driver accepts, as load() asked it.
 *
 * GL_TEXTURE_MAX_ANISOTROPY is core only from 4.6, above the version this library needs (version.h), so it is there only with GL_ARB_texture_filter_anisotropic or its EXT predecessor.
 *
 * @return GL_MAX_TEXTURE_MAX_ANISOTROPY, or 1, no anisotropy, without either extension.
 */
float maxSupportedAnisotropy();

} // namespace Vkm::OpenGL
