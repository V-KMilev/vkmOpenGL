#define VKM_LOG_CATEGORY "CONTEXT"

#include "vkm_opengl/core/object.h"

#include <utility>

#include "vkm_log/assert.h"

#include "vkm_opengl/detail/error_handle.h"
#include "vkm_opengl/detail/state.h"

namespace Vkm::OpenGL {

namespace {

const char* kindName(Object::Kind kind) {
    switch (kind) {
        case Object::Kind::Buffer:      return "buffer";
        case Object::Kind::Texture:     return "texture";
        case Object::Kind::VertexArray: return "vertex array";
        case Object::Kind::FrameBuffer: return "framebuffer";
        case Object::Kind::Sampler:     return "sampler";
        case Object::Kind::Program:     return "program";
    }
    return "object";
}

void labelName(Object::Kind kind, GLuint name, const std::string& label) {
    if (label.empty()) return;
    // The tail: an absolute path's file name is there.
    const size_t longest = state().longestLabel;
    const size_t cut     = label.size() > longest ? label.size() - longest : 0;
    const auto   length  = static_cast<GLsizei>(label.size() - cut);
    VKM_OPENGL_CHECK(glObjectLabel(static_cast<GLenum>(kind), name, length, label.data() + cut));
}

} // namespace

Object::Object(Kind kind)
    : m_kind(kind) {}

Object::~Object() {
    release();
}

Object::Object(Object && other) noexcept
    : m_kind(other.m_kind)
    , m_id(std::exchange(other.m_id, 0u)) {}

Object& Object::operator=(Object && other) noexcept {
    if (this != &other) {
        release();
        m_kind = other.m_kind;
        m_id   = std::exchange(other.m_id, 0u);
    }
    return *this;
}

void Object::release() noexcept {
    if (m_id == 0) return;
    deleteName(m_kind, m_id);
    --state().names;
    m_id = 0;
}

bool Object::adopt(uint32_t id, const std::string& label) {
    if (!VKM_GUARD(id != 0, "a GL object handed no name, as GL makes with no context current")) return false;
    release();
    m_id = id;
    ++state().names;
    labelName(m_kind, m_id, label);
    return true;
}

bool Object::named(const char* call) const {
    return VKM_GUARD(m_id != 0, "%s on a %s holding no name", call, kindName(m_kind));
}

} // namespace Vkm::OpenGL
