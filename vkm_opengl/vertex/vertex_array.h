#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/object.h"

namespace Vkm::OpenGL {

/// How a vertex attribute's stored values reach the shader.
enum class AttributeKind {
    Float,       ///< Converted to the float of the same value.
    Normalized,  ///< An integer mapped to 0..1 when unsigned, or to -1..1 when signed.
    Integer      ///< Kept an integer, for an int or uint input.
};

/**
 * @brief One command that VertexArray::multiDrawElementsIndirect() draws, laid out as GL reads it.
 */
struct DrawElementsIndirectCommand {
    uint32_t count         = 0;  ///< Indices in each instance.
    uint32_t instanceCount = 0;  ///< 0 draws nothing.
    uint32_t firstIndex    = 0;  ///< Its place in the index buffer.
    int32_t  baseVertex    = 0;  ///< Added to every index.
    uint32_t baseInstance  = 0;  ///< The first instance that a binding stepping per instance reads (VertexArray::setDivisor()).
};
static_assert(sizeof(DrawElementsIndirectCommand) == 20, "GL reads five packed words, in this order");
static_assert(offsetof(DrawElementsIndirectCommand, count) == 0);
static_assert(offsetof(DrawElementsIndirectCommand, instanceCount) == 4);
static_assert(offsetof(DrawElementsIndirectCommand, firstIndex) == 8);
static_assert(offsetof(DrawElementsIndirectCommand, baseVertex) == 12);
static_assert(offsetof(DrawElementsIndirectCommand, baseInstance) == 16);

/**
 * @brief The formats of the vertex attributes, the buffers that feed them, and the index buffer that its draws read.
 *
 * An attribute, an input of the vertex shader, reads from a binding, a numbered slot that setVertexBuffer() feeds. Each draw binds the vertex array that it is called on.
 */
class VertexArray : public Object {
    public:
        static constexpr uint32_t REMEMBERED_FEEDS = 16;  ///< GL guarantees this many. A binding past them is fed every time.

        /**
         * @brief Make an empty vertex array.
         *
         * Assign it a real one before it is set, fed or drawn.
         */
        VertexArray();

        /**
         * @brief Make a vertex array that reads no attribute and has no buffer.
         *
         * @param label The name a GPU debugger shows.
         */
        explicit VertexArray(const std::string& label);
        ~VertexArray() override = default;

        VertexArray(const VertexArray& other) = delete;
        VertexArray& operator=(const VertexArray& other) = delete;

        VertexArray(VertexArray && other) noexcept = default;
        VertexArray& operator=(VertexArray && other) noexcept = default;

        /**
         * @brief Set how often a binding steps to its next element.
         *
         * @param binding As setVertexBuffer() feeds it.
         * @param divisor How many instances each element serves. 0 steps once a vertex.
         */
        void setDivisor(uint32_t binding, uint32_t divisor);

        /**
         * @brief Draw @p count vertices from @p first, without indices (glDrawArrays).
         *
         * @param mode  The primitive, e.g. GL_LINES.
         * @param first Where a binding that steps per vertex starts to read. One that steps per instance starts at its first element.
         * @param count How many vertices to draw.
         */
        void drawArrays(GLenum mode, uint32_t first, uint32_t count) const;

        /**
         * @brief Have attribute @p index read from a binding, and turn the attribute on.
         *
         * @param index   The location of the shader's input.
         * @param binding The binding that the values come from.
         * @param count   How many values each vertex has, 1 to 4.
         * @param type    GL type of each stored value, e.g. GL_FLOAT or GL_UNSIGNED_SHORT.
         * @param offset  Where the attribute starts in each vertex, in bytes.
         * @param kind    How the values reach the shader.
         */
        void setAttribute(
            uint32_t index,
            uint32_t binding,
            uint32_t count,
            GLenum type,
            uint32_t offset,
            AttributeKind kind = AttributeKind::Float
        );

        /**
         * @brief Feed a binding from @p span.
         *
         * @param binding As setAttribute() names it.
         * @param span    Where the vertices are. Each draw reads what the buffer holds at that draw. An empty span changes nothing.
         * @param stride  Bytes from one vertex to the next.
         */
        void setVertexBuffer(uint32_t binding, const BufferSpan& span, uint32_t stride);

        /**
         * @brief Set the buffer that the indexed draws read.
         *
         * @param buffer Its indices are 32-bit and unsigned.
         */
        void setIndexBuffer(const Buffer& buffer);

        /**
         * @brief Draw @p count indices from @p firstIndex.
         *
         * @param mode       The primitive, e.g. GL_TRIANGLES.
         * @param count      How many indices to draw.
         * @param firstIndex Its place in the index buffer.
         * @param baseVertex Added to every index.
         */
        void drawElementsBaseVertex(
            GLenum mode,
            uint32_t count,
            uint32_t firstIndex,
            int32_t baseVertex
        ) const;

        /**
         * @brief Draw every command in @p commands, with one GL call.
         *
         * @param mode     The primitive, e.g. GL_TRIANGLES.
         * @param commands A whole number of DrawElementsIndirectCommand, tightly packed. The span's buffer stays bound for indirect draws. An empty span draws nothing.
         */
        void multiDrawElementsIndirect(GLenum mode, const BufferSpan& commands) const;

        /**
         * @brief Draw @p count vertices from @p first, @p instances times.
         *
         * @param mode      The primitive, e.g. GL_TRIANGLES.
         * @param first     Where a binding that steps per vertex starts to read. One that steps per instance starts at its first element.
         * @param count     How many vertices each instance has.
         * @param instances How many to draw. gl_InstanceID counts them from 0.
         */
        void drawArraysInstanced(GLenum mode, uint32_t first, uint32_t count, uint32_t instances) const;

        /**
         * @brief Draw several runs of vertices with one GL call: run i is @p counts[i] vertices from @p firsts[i].
         *
         * @param mode   The primitive, e.g. GL_TRIANGLES.
         * @param firsts The first vertex of each run. Null only when @p draws is 0.
         * @param counts How many vertices each run has. Null only when @p draws is 0.
         * @param draws  How many runs there are. 0 does nothing.
         */
        void multiDrawArrays(
            GLenum mode,
            const uint32_t* firsts,
            const uint32_t* counts,
            uint32_t draws
        ) const;

    private:
        /// What a binding was last fed.
        struct Feed {
            GLuint   buffer  = 0;
            uint32_t offset  = 0;
            uint32_t stride  = 0;
            uint64_t deleted = 0;      ///< State::deletedBuffers then. After another deletion, the name may be another buffer's.
            bool     set     = false;
        };

    private:
        std::array<Feed, REMEMBERED_FEEDS> m_feeds{};
};

} // namespace Vkm::OpenGL
