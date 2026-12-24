#define VKM_LOG_CATEGORY "CONTEXT"

#include "vkm_opengl/detail/state.h"

#include <algorithm>

#include "vkm_opengl/detail/error_handle.h"

namespace Vkm::OpenGL {

namespace {

float queryMaxAnisotropy() {
    // Without one of these extensions, GL does not take the query.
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

uint64_t queryTimerMask() {
    GLint bits = 0;
    VKM_OPENGL_CHECK(glGetQueryiv(GL_TIMESTAMP, GL_QUERY_COUNTER_BITS, &bits));
    return bits >= 64 ? ~uint64_t{0} : (uint64_t{1} << bits) - 1;
}

void sendRecord() {
    const State::Raster& raster = state().raster;
    setCapability(GL_DEPTH_TEST, raster.depthTest);
    setCapability(GL_CULL_FACE, raster.faceCulling);
    setCapability(GL_BLEND, raster.blending);
    setCapability(GL_SCISSOR_TEST, raster.scissorTest);
    setCapability(GL_SAMPLE_ALPHA_TO_COVERAGE, raster.alphaToCoverage);
    setCapability(GL_DEPTH_CLAMP, raster.depthClamp);
    setCapability(GL_POLYGON_OFFSET_FILL, raster.offsetFill);
    setCapability(GL_POLYGON_OFFSET_LINE, raster.offsetLine);
    setCapability(GL_POLYGON_OFFSET_POINT, raster.offsetPoint);
    const std::array<bool, 4>& mask = raster.colorMask;
    VKM_OPENGL_CHECK(glColorMask(mask[0], mask[1], mask[2], mask[3]));
    VKM_OPENGL_CHECK(glDepthMask(raster.depthWrite));
    VKM_OPENGL_CHECK(glDepthFunc(raster.depthFunc));
    VKM_OPENGL_CHECK(glCullFace(raster.cullFace));
    VKM_OPENGL_CHECK(glFrontFace(raster.frontFace));
    VKM_OPENGL_CHECK(glBlendFunc(raster.blendSrc, raster.blendDst));
    VKM_OPENGL_CHECK(glPolygonMode(GL_FRONT_AND_BACK, raster.polygonMode));
    VKM_OPENGL_CHECK(glPolygonOffset(raster.offsetFactor, raster.offsetUnits));

    VKM_OPENGL_CHECK(glBindVertexArray(state().array));
    VKM_OPENGL_CHECK(glUseProgram(state().program));
    VKM_OPENGL_CHECK(glBindFramebuffer(GL_FRAMEBUFFER, state().framebuffer));
    VKM_OPENGL_CHECK(glBindBuffer(GL_DRAW_INDIRECT_BUFFER, state().indirect));
}

template <typename Matches>
void forgetAttached(Matches matches) {
    std::vector<State::Attached>& attached = state().attached;
    attached.erase(std::remove_if(attached.begin(), attached.end(), matches), attached.end());
}

void stepBack(size_t& place, size_t forgotten) {
    if (forgotten < place) --place;
}

template <typename Kept, typename... Places>
void forgetKept(std::vector<Kept>& kept, GLuint name, Places&... places) {
    const auto named = [name](const Kept& one) { return one.name == name; };
    const auto found = std::find_if(kept.begin(), kept.end(), named);
    if (found == kept.end()) return;
    // The objects after it move down a place, so each place past it moves with them.
    (stepBack(places, static_cast<size_t>(found - kept.begin())), ...);
    kept.erase(found);
}

} // namespace

State& state() {
    // Made at first use, so that a static object in another file may call the library.
    static State s_state;
    return s_state;
}

void resetState() {
    state()               = State{};
    state().maxAnisotropy = queryMaxAnisotropy();
    state().longestLabel  = queryLongestLabel();
    state().colorPoints   = queryColorPoints();
    state().timerMask     = queryTimerMask();
    sendRecord();
}

void setCapability(GLenum capability, bool enable) {
    if (enable) VKM_OPENGL_CHECK(glEnable(capability));
    else        VKM_OPENGL_CHECK(glDisable(capability));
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
    // GL holds the texture at both points, and either can be changed on its own later.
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

void rememberKept(const State::KeptTexture& texture) {
    state().keptTextures.push_back(texture);
}

void rememberKept(const State::KeptBuffer& buffer) {
    state().keptBuffers.push_back(buffer);
}

void deleteName(Object::Kind kind, GLuint name) {
    if (name == 0) return;
    // The driver may hand a deleted name out again, so the record must forget it.
    switch (kind) {
        case Object::Kind::Buffer:
            VKM_OPENGL_CHECK(glDeleteBuffers(1, &name));
            if (state().indirect == name) state().indirect = 0;
            ++state().deletedBuffers;
            forgetKept(state().keptBuffers, name, state().nextBuffer);
            break;
        case Object::Kind::Texture:
            // The driver detaches the texture from the bound framebuffer alone. Attached to another, its storage would live on.
            for (const State::Attached& held : state().attached) {
                if (held.texture != name) continue;
                VKM_OPENGL_CHECK(glNamedFramebufferTexture(held.framebuffer, held.point, 0, 0));
            }
            forgetAttached([name](const State::Attached& held) { return held.texture == name; });
            VKM_OPENGL_CHECK(glDeleteTextures(1, &name));
            // The driver unbinds it from its own target alone, so the unit may still hold a texture of another kind.
            for (State::Unit& unit : state().units) {
                if (unit == name) unit.reset();
            }
            forgetKept(state().keptTextures, name, state().nextTexture, state().texturesMet);
            break;
        case Object::Kind::VertexArray:
            VKM_OPENGL_CHECK(glDeleteVertexArrays(1, &name));
            if (state().array == name) state().array = 0;
            break;
        case Object::Kind::Program:
            VKM_OPENGL_CHECK(glDeleteProgram(name));
            // A deleted program in use lives until another is used.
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
