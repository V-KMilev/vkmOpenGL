#define VKM_LOG_CATEGORY "BUFFER"

#include "vkm_opengl/vertex/vertex_array.h"

#include <cstdint>

#include "vkm_log/assert.h"

#include "vkm_opengl/detail/error_handle.h"
#include "vkm_opengl/detail/state.h"

namespace Vkm::OpenGL {

VertexArray::VertexArray() : Object(Kind::VertexArray) {}

VertexArray::VertexArray(const std::string& label) : Object(Kind::VertexArray) {
    GLuint name = 0;
    VKM_OPENGL_CHECK(glCreateVertexArrays(1, &name));
    if (!adopt(name, label)) return;
}

void VertexArray::setDivisor(uint32_t binding, uint32_t divisor) {
    if (!named(__func__)) return;
    VKM_OPENGL_CHECK(glVertexArrayBindingDivisor(id(), binding, divisor));
}

void VertexArray::drawArrays(GLenum mode, uint32_t first, uint32_t count) const {
    if (!named(__func__)) return;
    bindVertexArray(id());
    VKM_OPENGL_CHECK(glDrawArrays(mode, static_cast<GLint>(first), static_cast<GLsizei>(count)));
}

void VertexArray::setAttribute(
    uint32_t index,
    uint32_t binding,
    uint32_t count,
    GLenum type,
    uint32_t offset,
    AttributeKind kind
) {
    if (!named(__func__)) return;
    if (!VKM_GUARD(count >= 1 && count <= 4, "attribute %u of %u values, not 1 to 4", index, count)) return;
    VKM_OPENGL_CHECK(glEnableVertexArrayAttrib(id(), index));
    const auto values = static_cast<GLint>(count);
    switch (kind) {
        case AttributeKind::Float:
            VKM_OPENGL_CHECK(glVertexArrayAttribFormat(id(), index, values, type, GL_FALSE, offset));
            break;
        case AttributeKind::Normalized:
            VKM_OPENGL_CHECK(glVertexArrayAttribFormat(id(), index, values, type, GL_TRUE, offset));
            break;
        case AttributeKind::Integer:
            VKM_OPENGL_CHECK(glVertexArrayAttribIFormat(id(), index, values, type, offset));
            break;
    }
    VKM_OPENGL_CHECK(glVertexArrayAttribBinding(id(), index, binding));
}

void VertexArray::setVertexBuffer(uint32_t binding, const BufferSpan& span, uint32_t stride) {
    if (!named(__func__) || !span) return;
    if (binding < REMEMBERED_FEEDS) {
        Feed& feed = m_feeds[binding];
        const uint64_t deleted = state().deletedBuffers;
        if (feed.set && feed.buffer == span.buffer && feed.offset == span.offset && feed.stride == stride
            && feed.deleted == deleted) {
            return;
        }
        feed = Feed{span.buffer, span.offset, stride, deleted, true};
    }
    const auto at   = static_cast<GLintptr>(span.offset);
    const auto step = static_cast<GLsizei>(stride);
    VKM_OPENGL_CHECK(glVertexArrayVertexBuffer(id(), binding, span.buffer, at, step));
}

void VertexArray::setIndexBuffer(const Buffer& buffer) {
    if (!named(__func__)) return;
    VKM_OPENGL_CHECK(glVertexArrayElementBuffer(id(), buffer.id()));
}

void VertexArray::drawElementsBaseVertex(
    GLenum mode,
    uint32_t count,
    uint32_t firstIndex,
    int32_t baseVertex
) const {
    if (!named(__func__)) return;
    bindVertexArray(id());
    const auto* at    = reinterpret_cast<const void*>(uintptr_t{firstIndex} * sizeof(uint32_t));
    const auto  drawn = static_cast<GLsizei>(count);
    VKM_OPENGL_CHECK(glDrawElementsBaseVertex(mode, drawn, GL_UNSIGNED_INT, at, baseVertex));
}

void VertexArray::multiDrawElementsIndirect(GLenum mode, const BufferSpan& commands) const {
    if (!named(__func__) || !commands) return;
    const uint32_t command = sizeof(DrawElementsIndirectCommand);
    const bool whole = VKM_GUARD(
        commands.bytes % command == 0,
        "draw commands of %u bytes, not a whole number of %u byte commands",
        commands.bytes,
        command
    );
    if (!whole) return;
    bindVertexArray(id());
    bindIndirect(commands.buffer);
    const auto* at    = reinterpret_cast<const void*>(uintptr_t{commands.offset});
    const auto  count = static_cast<GLsizei>(commands.bytes / command);
    VKM_OPENGL_CHECK(glMultiDrawElementsIndirect(mode, GL_UNSIGNED_INT, at, count, 0));
}

void VertexArray::drawArraysInstanced(GLenum mode, uint32_t first, uint32_t count, uint32_t instances) const {
    if (!named(__func__)) return;
    bindVertexArray(id());
    const auto at    = static_cast<GLint>(first);
    const auto drawn = static_cast<GLsizei>(count);
    VKM_OPENGL_CHECK(glDrawArraysInstanced(mode, at, drawn, static_cast<GLsizei>(instances)));
}

void VertexArray::multiDrawArrays(
    GLenum mode,
    const uint32_t* firsts,
    const uint32_t* counts,
    uint32_t draws
) const {
    if (!named(__func__) || draws == 0) return;
    const bool held = VKM_GUARD(
        firsts != nullptr && counts != nullptr,
        "%u runs drawn from a null list of firsts or of counts",
        draws
    );
    if (!held) return;
    bindVertexArray(id());
    // GL reads these as signed integers, which are the same bytes below 2^31.
    const auto* at    = reinterpret_cast<const GLint*>(firsts);
    const auto* drawn = reinterpret_cast<const GLsizei*>(counts);
    VKM_OPENGL_CHECK(glMultiDrawArrays(mode, at, drawn, static_cast<GLsizei>(draws)));
}

} // namespace Vkm::OpenGL
