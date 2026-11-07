#define VKM_LOG_CATEGORY "TEXTURE"

#include "vkm_opengl/texture/texture_view.h"

#include <utility>

#include "vkm_log/assert.h"

#include "vkm_opengl/detail/error_handle.h"
#include "vkm_opengl/detail/range.h"
#include "vkm_opengl/detail/sampling.h"
#include "vkm_opengl/detail/state.h"
#include "vkm_opengl/texture/texture.h"

namespace Vkm::OpenGL {

TextureView::TextureView() : Object(Kind::Texture) {}

TextureView::TextureView(
    const std::string& label,
    const Texture& texture,
    GLenum format,
    uint32_t level,
    uint32_t levels,
    const Sampling& sampling
)
    : Object(Kind::Texture)
{
    const TextureShape& shape = texture.shape();
    const bool held = VKM_GUARD(texture.id() != 0, "view '%s' of no texture", label.c_str())
        && VKM_GUARD(
            levels > 0 && fits(level, levels, shape.levels),
            "view '%s' of %u levels from level %u of a texture with %u levels",
            label.c_str(),
            levels,
            level,
            shape.levels
        )
        && samplingHeld(sampling);
    if (!held) return;
    // To a view, the slices of a 3D texture are not layers.
    const GLuint layers = shape.target == GL_TEXTURE_3D ? 1 : texture.layers();
    // glTextureView takes only a name that was never bound, so it is generated, not created.
    GLuint name = 0;
    VKM_OPENGL_CHECK(glGenTextures(1, &name));
    VKM_OPENGL_CHECK(glTextureView(name, shape.target, texture.id(), format, level, levels, 0, layers));
    if (!adopt(name, label)) return;
    m_sampling = sampling;
    applySampling(Kind::Texture, name, sampling);
}

TextureView::TextureView(TextureView && other) noexcept
    : Object(std::move(other))
    , m_sampling(other.m_sampling) {}

TextureView& TextureView::operator=(TextureView && other) noexcept {
    if (this != &other) {
        Object::operator=(std::move(other));
        m_sampling = other.m_sampling;
    }
    return *this;
}

void TextureView::setSampling(const Sampling& sampling) {
    if (!samplingHeld(sampling) || sampling == m_sampling) return;
    m_sampling = sampling;
    if (id() != 0) applySampling(Kind::Texture, id(), sampling);
}

void TextureView::bindSlot(uint32_t slot) const {
    bindTextureUnit(slot, id());
}

} // namespace Vkm::OpenGL
