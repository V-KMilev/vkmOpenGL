#define VKM_LOG_CATEGORY "CONTEXT"

#include "vkm_opengl/detail/state.h"

#include <algorithm>

#include "vkm_opengl/detail/error_handle.h"

namespace Vkm::OpenGL {

namespace {

float queryMaxAnisotropy() {
    // The query is legal only with one of the extensions that name the limit.
    if (!GLAD_GL_ARB_texture_filter_anisotropic && !GLAD_GL_EXT_texture_filter_anisotropic) return 1.0f;
    GLfloat limit = 1.0f;
    VKM_OPENGL_CHECK(glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &limit));
    return std::max(limit, 1.0f);
}

size_t queryLongestLabel() {
    GLint limit = 0;
    VKM_OPENGL_CHECK(glGetIntegerv(GL_MAX_LABEL_LENGTH, &limit));
    return static_cast<size_t>(limit - 1);
}

uint32_t queryColorPoints() {
    GLint limit = 0;
    VKM_OPENGL_CHECK(glGetIntegerv(GL_MAX_COLOR_ATTACHMENTS, &limit));
    return static_cast<uint32_t>(limit);
}

template <typename Matches>
void forgetAttached(Matches matches) {
    std::vector<State::Attached>& attached = state().attached;
    attached.erase(std::remove_if(attached.begin(), attached.end(), matches), attached.end());
}

} // namespace

State& state() {
    // Made on first use, so a static of another file that calls in as it is made finds it made.
    static State s_state;
    return s_state;
}

void resetState() {
    state()               = State{};
    state().maxAnisotropy = queryMaxAnisotropy();
    state().longestLabel  = queryLongestLabel();
    state().colorPoints   = queryColorPoints();
    state().units.fill(GLuint{0});
}

void bindTextureUnit(uint32_t unit, GLuint texture) {
    if (unit < State::REMEMBERED_UNITS) {
        if (state().units[unit] == texture) return;
        state().units[unit] = texture;
    }
    VKM_OPENGL_CHECK(glBindTextureUnit(unit, texture));
}

void bindVertexArray(GLuint array) {
    if (state().array == array) return;
    VKM_OPENGL_CHECK(glBindVertexArray(array));
    state().array = array;
}

void useProgram(GLuint program) {
    if (state().program == program) return;
    VKM_OPENGL_CHECK(glUseProgram(program));
    state().program = program;
}

void bindFramebuffer(GLuint framebuffer) {
    if (state().framebuffer == framebuffer) return;
    VKM_OPENGL_CHECK(glBindFramebuffer(GL_FRAMEBUFFER, framebuffer));
    state().framebuffer = framebuffer;
}

void bindIndirect(GLuint buffer) {
    if (state().indirect == buffer) return;
    VKM_OPENGL_CHECK(glBindBuffer(GL_DRAW_INDIRECT_BUFFER, buffer));
    state().indirect = buffer;
}

void rememberAttached(GLuint framebuffer, GLenum point, GLuint texture) {
    // GL holds it at both points, and either can be given another texture, or none, alone.
    if (point == GL_DEPTH_STENCIL_ATTACHMENT) {
        rememberAttached(framebuffer, GL_DEPTH_ATTACHMENT, texture);
        rememberAttached(framebuffer, GL_STENCIL_ATTACHMENT, texture);
        return;
    }
    forgetAttached([&](const State::Attached& held) {
        return held.framebuffer == framebuffer && held.point == point;
    });
    if (texture != 0) state().attached.push_back(State::Attached{framebuffer, point, texture});
}

void deleteName(Object::Kind kind, GLuint name) {
    if (name == 0) return;
    // The driver unbinds a deleted buffer, texture or vertex array from this context's bindings, and a program in use goes once another is: whatever is handed its name again is bound anew. A texture goes from its own target's binding alone, so a unit that held it may still hold another kind's. The driver detaches a texture from the bound framebuffer alone; attached to another, its storage would live on there.
    switch (kind) {
        case Object::Kind::Buffer:
            VKM_OPENGL_CHECK(glDeleteBuffers(1, &name));
            if (state().indirect == name) state().indirect = 0;
            ++state().deletedBuffers;
            break;
        case Object::Kind::Texture:
            for (const State::Attached& held : state().attached) {
                if (held.texture != name) continue;
                VKM_OPENGL_CHECK(glNamedFramebufferTexture(held.framebuffer, held.point, 0, 0));
            }
            forgetAttached([name](const State::Attached& held) { return held.texture == name; });
            VKM_OPENGL_CHECK(glDeleteTextures(1, &name));
            for (State::Unit& unit : state().units) {
                if (unit == name) unit.reset();
            }
            break;
        case Object::Kind::VertexArray:
            VKM_OPENGL_CHECK(glDeleteVertexArrays(1, &name));
            if (state().array == name) state().array = 0;
            break;
        case Object::Kind::Program:
            VKM_OPENGL_CHECK(glDeleteProgram(name));
            if (state().program == name) state().program = 0;
            break;
        case Object::Kind::FrameBuffer:
            VKM_OPENGL_CHECK(glDeleteFramebuffers(1, &name));
            if (state().framebuffer == name) state().framebuffer = 0;
            forgetAttached([name](const State::Attached& held) { return held.framebuffer == name; });
            break;
        case Object::Kind::Sampler:
            VKM_OPENGL_CHECK(glDeleteSamplers(1, &name));
            break;
    }
}

} // namespace Vkm::OpenGL
