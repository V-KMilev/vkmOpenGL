#pragma once

#include "vkm_opengl/core/gl.h"

namespace Vkm::OpenGL {

/**
 * @brief How a texture, a view or a sampler is read, in GL's own values.
 */
struct Sampling {
    GLenum wrapS         = GL_CLAMP_TO_EDGE;  ///< Past 0 and 1 along s, the width: GL_REPEAT, GL_MIRRORED_REPEAT, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_BORDER or GL_MIRROR_CLAMP_TO_EDGE.
    GLenum wrapT         = GL_CLAMP_TO_EDGE;  ///< The same along t, the height.
    GLenum wrapR         = GL_CLAMP_TO_EDGE;  ///< The same along r, the depth of a 3D texture.
    GLenum minFilter     = GL_LINEAR;         ///< Where the texture is shrunk: GL_NEAREST or GL_LINEAR, which read level 0 alone, or a GL_*_MIPMAP_* filter.
    GLenum magFilter     = GL_LINEAR;         ///< Where the texture is enlarged: GL_NEAREST or GL_LINEAR.
    float  maxAnisotropy = 1.0f;              ///< A finite number, clamped to 1 (none) to maxSupportedAnisotropy(). A minFilter that reads level 0 alone gets none.
    GLenum compare       = GL_NONE;           ///< GL_NONE reads the stored value. GL_NEVER to GL_ALWAYS compare with it: a `sampler2DShadow` then gives the share of the filtered texels that passed.

    /// Whether @p other holds the same values.
    bool operator==(const Sampling& other) const;
    bool operator!=(const Sampling& other) const { return !(*this == other); }
};

/**
 * @brief The highest degree of anisotropic filtering that this driver takes, as load() asked it.
 *
 * @return GL_MAX_TEXTURE_MAX_ANISOTROPY, or 1, which is none, when the driver has neither the ARB nor the EXT extension for it.
 */
float maxSupportedAnisotropy();

} // namespace Vkm::OpenGL
