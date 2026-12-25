#define VKM_LOG_CATEGORY "TEXTURE"

#include "vkm_opengl/texture/multisample_texture.h"

#include <algorithm>
#include <utility>

#include "vkm_log/assert.h"

#include "vkm_opengl/detail/error_handle.h"
#include "vkm_opengl/detail/state.h"

namespace Vkm::OpenGL {

MultisampleTexture::MultisampleTexture() : Object(Kind::Texture) {}

MultisampleTexture::MultisampleTexture(
    const std::string& label,
    GLenum format,
    uint32_t width,
    uint32_t height,
    uint32_t samples
)
    : Object(Kind::Texture)
{
    // GL lists the format's sample counts, the most first, and none for a format that it does not render.
    GLint most = 0;
    VKM_OPENGL_CHECK(glGetInternalformativ(GL_TEXTURE_2D_MULTISAMPLE, format, GL_SAMPLES, 1, &most));
    const bool held = VKM_GUARD(
        width > 0 && height > 0 && samples > 0 && samples <= static_cast<uint32_t>(std::max(most, 0)),
        "a %ux%u texture '%s' of %u samples: no texel, or samples not 1 to the %d its format takes",
        width,
        height,
        label.c_str(),
        samples,
        most
    );
    if (!held) return;
    GLuint name = 0;
    VKM_OPENGL_CHECK(glCreateTextures(GL_TEXTURE_2D_MULTISAMPLE, 1, &name));
    if (!adopt(name, label)) return;
    m_format  = format;
    m_width   = width;
    m_height  = height;
    m_samples = samples;
    const auto across = static_cast<GLsizei>(width);
    const auto down   = static_cast<GLsizei>(height);
    const auto count  = static_cast<GLsizei>(samples);
    VKM_OPENGL_CHECK(glTextureStorage2DMultisample(name, count, format, across, down, GL_TRUE));
    rememberKept(State::KeptTexture{name, GL_TEXTURE_2D_MULTISAMPLE, format, samples, 1, 1});
}

MultisampleTexture::MultisampleTexture(MultisampleTexture && other) noexcept
    : Object(std::move(other))
    , m_format(std::exchange(other.m_format, GLenum{GL_NONE}))
    , m_width(std::exchange(other.m_width, 0u))
    , m_height(std::exchange(other.m_height, 0u))
    , m_samples(std::exchange(other.m_samples, 0u)) {}

MultisampleTexture& MultisampleTexture::operator=(MultisampleTexture && other) noexcept {
    if (this != &other) {
        Object::operator=(std::move(other));
        m_format  = std::exchange(other.m_format, GLenum{GL_NONE});
        m_width   = std::exchange(other.m_width, 0u);
        m_height  = std::exchange(other.m_height, 0u);
        m_samples = std::exchange(other.m_samples, 0u);
    }
    return *this;
}

void MultisampleTexture::bindSlot(uint32_t slot) const {
    bindTextureUnit(slot, id());
}

} // namespace Vkm::OpenGL
