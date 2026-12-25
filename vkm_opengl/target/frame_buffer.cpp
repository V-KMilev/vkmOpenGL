#define VKM_LOG_CATEGORY "BUFFER"

#include "vkm_opengl/target/frame_buffer.h"

#include <algorithm>

#include "vkm_log/assert.h"

#include "vkm_opengl/detail/error_handle.h"
#include "vkm_opengl/detail/state.h"
#include "vkm_opengl/detail/texture.h"
#include "vkm_opengl/texture/multisample_texture.h"
#include "vkm_opengl/texture/texture.h"

namespace Vkm::OpenGL {

namespace {

bool colorPoint(GLenum attachment) {
    return attachment >= GL_COLOR_ATTACHMENT0 && attachment - GL_COLOR_ATTACHMENT0 < state().colorPoints;
}

[[nodiscard]] bool attachable(GLuint framebuffer, GLenum point) {
    const bool depth = point == GL_DEPTH_ATTACHMENT || point == GL_STENCIL_ATTACHMENT
        || point == GL_DEPTH_STENCIL_ATTACHMENT;
    return VKM_GUARD(framebuffer != 0, "the window's framebuffer holds no texture")
        && VKM_GUARD(colorPoint(point) || depth, "0x%x is no attachment point of a framebuffer", point);
}

bool drawable(GLuint framebuffer, GLenum attachment) {
    if (attachment == GL_NONE) return true;
    if (framebuffer == 0) return attachment == GL_BACK || attachment == GL_FRONT;
    return colorPoint(attachment);
}

// A driver can build the program in use again for the framebuffer a clear writes, though it draws nothing.
template <typename Clear>
void withNoProgram(const Clear& clear) {
    const GLuint used = state().program;
    useProgram(0);
    clear();
    useProgram(used);
}

} // namespace

FrameBuffer::FrameBuffer() : Object(Kind::FrameBuffer) {}

FrameBuffer::FrameBuffer(const std::string& label) : Object(Kind::FrameBuffer) {
    GLuint framebuffer = 0;
    VKM_OPENGL_CHECK(glCreateFramebuffers(1, &framebuffer));
    if (!adopt(framebuffer, label)) return;
}

void FrameBuffer::bind() const {
    bindFramebuffer(id());
}

void FrameBuffer::clearColor(uint32_t drawBuffer, const glm::vec4& rgba) {
    const auto buffer = static_cast<GLint>(drawBuffer);
    withNoProgram([&] { VKM_OPENGL_CHECK(glClearNamedFramebufferfv(id(), GL_COLOR, buffer, &rgba[0])); });
}

void FrameBuffer::clearColorUnsigned(uint32_t drawBuffer, const glm::uvec4& rgba) {
    const auto buffer = static_cast<GLint>(drawBuffer);
    withNoProgram([&] { VKM_OPENGL_CHECK(glClearNamedFramebufferuiv(id(), GL_COLOR, buffer, &rgba[0])); });
}

void FrameBuffer::clearDepth(float depth) {
    // GL clears depth only while depth writes are on.
    const bool writes = state().raster.depthWrite;
    if (!writes) VKM_OPENGL_CHECK(glDepthMask(GL_TRUE));
    withNoProgram([&] { VKM_OPENGL_CHECK(glClearNamedFramebufferfv(id(), GL_DEPTH, 0, &depth)); });
    if (!writes) VKM_OPENGL_CHECK(glDepthMask(GL_FALSE));
}

void FrameBuffer::attach(GLenum point, const Texture& texture, uint32_t level) {
    if (!attachable(id(), point) || !levelHeld(level, texture.shape().levels)) return;
    VKM_OPENGL_CHECK(glNamedFramebufferTexture(id(), point, texture.id(), static_cast<GLint>(level)));
    rememberAttached(id(), point, texture.id());
}

void FrameBuffer::attach(GLenum point, const MultisampleTexture& texture) {
    if (!attachable(id(), point)) return;
    if (!VKM_GUARD(texture.id() != 0, "framebuffer %u given no texture at 0x%x", id(), point)) return;
    VKM_OPENGL_CHECK(glNamedFramebufferTexture(id(), point, texture.id(), 0));
    rememberAttached(id(), point, texture.id());
}

void FrameBuffer::attachLayer(GLenum point, const Texture& texture, uint32_t level, uint32_t layer) {
    if (!attachable(id(), point) || !levelHeld(level, texture.shape().levels)) return;
    const GLenum kind = texture.shape().target;
    if (!VKM_GUARD(kind != GL_TEXTURE_2D, "a layer attached of a 2D texture, which has none")) return;
    if (!layerHeld(layer, texture.layers(level))) return;
    const auto at    = static_cast<GLint>(level);
    const auto which = static_cast<GLint>(layer);
    VKM_OPENGL_CHECK(glNamedFramebufferTextureLayer(id(), point, texture.id(), at, which));
    rememberAttached(id(), point, texture.id());
}

void FrameBuffer::setDrawBuffers(const GLenum* attachments, uint32_t count) {
    if (!VKM_GUARD(attachments != nullptr || count == 0, "%u draw buffers set from null", count)) return;
    if (!VKM_GUARD(id() != 0 || count <= 1, "%u draw buffers set on the window's framebuffer", count)) return;
    for (uint32_t at = 0; at < count; ++at) {
        const GLenum attachment = attachments[at];
        const GLenum* before = attachments + at;
        const bool once = attachment == GL_NONE || std::find(attachments, before, attachment) == before;
        const bool held = VKM_GUARD(
            drawable(id(), attachment) && once,
            "draw buffer %u of framebuffer %u set to 0x%x: none it draws into, or one named before",
            at,
            id(),
            attachment
        );
        if (!held) return;
    }
    // Every FrameBuffer made by default, or moved from, is the window's, so none of them can remember.
    const bool kept = id() != 0 && count <= REMEMBERED_DRAW_BUFFERS;
    const auto held = m_drawBuffers.begin();
    if (kept && count == m_drawBufferCount && std::equal(attachments, attachments + count, held)) return;
    // Only the call for one draw buffer takes GL_FRONT for a window that has a single buffer.
    if (count == 1) {
        VKM_OPENGL_CHECK(glNamedFramebufferDrawBuffer(id(), attachments[0]));
    } else {
        VKM_OPENGL_CHECK(glNamedFramebufferDrawBuffers(id(), static_cast<GLsizei>(count), attachments));
    }
    m_drawBufferCount = count;
    if (kept) std::copy(attachments, attachments + count, m_drawBuffers.begin());
}

void FrameBuffer::setDrawBuffer(GLenum attachment) {
    setDrawBuffers(&attachment, 1);
}

void FrameBuffer::setReadBuffer(GLenum attachment) {
    if (!VKM_GUARD(drawable(id(), attachment), "framebuffer %u read from 0x%x", id(), attachment)) return;
    if (id() != 0 && m_readBuffer == attachment) return;
    VKM_OPENGL_CHECK(glNamedFramebufferReadBuffer(id(), attachment));
    m_readBuffer = attachment;
}

bool FrameBuffer::isComplete() const {
    GLenum status = GL_NONE;
    VKM_OPENGL_CHECK(status = glCheckNamedFramebufferStatus(id(), GL_FRAMEBUFFER));

    if (status != GL_FRAMEBUFFER_COMPLETE) {
        const char* errorStr = "Unknown error";
        switch (status) {
            case GL_FRAMEBUFFER_UNDEFINED:                     errorStr = "UNDEFINED"; break;
            case GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT:         errorStr = "INCOMPLETE_ATTACHMENT"; break;
            case GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT: errorStr = "MISSING_ATTACHMENT"; break;
            case GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER:        errorStr = "INCOMPLETE_DRAW_BUFFER"; break;
            case GL_FRAMEBUFFER_INCOMPLETE_READ_BUFFER:        errorStr = "INCOMPLETE_READ_BUFFER"; break;
            case GL_FRAMEBUFFER_UNSUPPORTED:                   errorStr = "UNSUPPORTED"; break;
            case GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE:        errorStr = "INCOMPLETE_MULTISAMPLE"; break;
            case GL_FRAMEBUFFER_INCOMPLETE_LAYER_TARGETS:      errorStr = "INCOMPLETE_LAYER_TARGETS"; break;
        }
        LOG_ERROR("Framebuffer [ID:%u] incomplete: %s", id(), errorStr);
    }

    return status == GL_FRAMEBUFFER_COMPLETE;
}

void FrameBuffer::blit(
    const FrameBuffer& source,
    FrameBuffer& target,
    int32_t srcX0,
    int32_t srcY0,
    int32_t srcX1,
    int32_t srcY1,
    int32_t dstX0,
    int32_t dstY0,
    int32_t dstX1,
    int32_t dstY1,
    GLbitfield mask,
    GLenum filter
) {
    const GLbitfield every = GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT;
    const bool colorAlone = (mask & ~GLbitfield{GL_COLOR_BUFFER_BIT}) == 0;
    const bool held       = VKM_GUARD(
        (mask & ~every) == 0 && (filter == GL_NEAREST || (filter == GL_LINEAR && colorAlone)),
        "a blit of mask 0x%x filtered by 0x%x",
        mask,
        filter
    );
    if (!held) return;
    VKM_OPENGL_CHECK(glBlitNamedFramebuffer(
        source.id(),
        target.id(),
        srcX0,
        srcY0,
        srcX1,
        srcY1,
        dstX0,
        dstY0,
        dstX1,
        dstY1,
        mask,
        filter
    ));
}

} // namespace Vkm::OpenGL
