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
    Float,       ///< Converted to float as they are: a float, or an integer's value.
    Normalized,  ///< An integer mapped to 0..1 (unsigned) or -1..1 (signed).
    Integer      ///< Kept an integer, for an int or uint input; past 2^24 a float would lose it.
};

/**
 * @brief One record of the command list glMultiDrawElementsIndirect reads, laid out as GL reads it: five packed 32-bit words (VertexArray::multiDrawElementsIndirect).
 *
 * baseInstance offsets every attribute at a non-zero divisor, so each command can read its own slice of one per-instance list.
 */
struct DrawElementsIndirectCommand {
    uint32_t count         = 0;  ///< Indices per instance.
    uint32_t instanceCount = 0;  ///< Instances drawn; none draws nothing.
    uint32_t firstIndex    = 0;  ///< The first index's place in the index buffer.
    int32_t  baseVertex    = 0;  ///< Added to every index.
    uint32_t baseInstance  = 0;  ///< The first instance an attribute at a non-zero divisor reads.
};
static_assert(sizeof(DrawElementsIndirectCommand) == 20, "GL reads five packed words, in this order");
static_assert(offsetof(DrawElementsIndirectCommand, count) == 0);
static_assert(offsetof(DrawElementsIndirectCommand, instanceCount) == 4);
static_assert(offsetof(DrawElementsIndirectCommand, firstIndex) == 8);
static_assert(offsetof(DrawElementsIndirectCommand, baseVertex) == 12);
static_assert(offsetof(DrawElementsIndirectCommand, baseInstance) == 16);

/**
 * @brief A vertex array: the attribute formats, the buffers feeding them and the index buffer its draws read.
 *
 * Each draw binds the array it is called on, but one of an empty span or of no runs.
 *
 * A bind or a feed that changes nothing goes no further (docs/how-it-works.md, "What it remembers", says why).
 */
class VertexArray : public Object {
    public:
        static constexpr uint32_t REMEMBERED_FEEDS = 16;  ///< The bindings whose feed setVertexBuffer() remembers, as many as GL guarantees; a higher one is fed every time.

        /// No vertex array: to set, feed or draw it, assign it a made one.
        VertexArray();

        /**
         * @brief Make a vertex array with no attribute read and no buffer fed.
         *
         * @param label What a debugger shows it as, cut to what the driver takes, as Object::adopt() says.
         */
        explicit VertexArray(const std::string& label);
        ~VertexArray() override = default;

        VertexArray(const VertexArray& other) = delete;
        VertexArray& operator=(const VertexArray& other) = delete;

        VertexArray(VertexArray && other) noexcept = default;
        VertexArray& operator=(VertexArray && other) noexcept = default;

        /**
         * @brief Step binding @p binding once every @p divisor instances, not per vertex.
         *
         * @param binding The binding, as setVertexBuffer() feeds it.
         * @param divisor Instances per step; 0 steps per vertex.
         */
        void setDivisor(uint32_t binding, uint32_t divisor);

        /**
         * @brief Draw @p count non-indexed vertices from this vertex array with glDrawArrays.
         *
         * For geometry that has no index buffer (debug lines, point clouds).
         *
         * @param mode  The primitive, e.g. GL_LINES.
         * @param first The first vertex drawn: where a binding stepped per vertex starts reading; one setDivisor() steps per instance starts at its own first element.
         * @param count How many, from @p first.
         */
        void drawArrays(GLenum mode, uint32_t first, uint32_t count) const;

        /**
         * @brief Read attribute @p index from binding @p binding, and enable it.
         *
         * @param index   The shader input's location.
         * @param binding The binding its vertices come from (setVertexBuffer).
         * @param count   Values per vertex, 1..4.
         * @param type    GL type of each stored value, e.g. GL_FLOAT or GL_UNSIGNED_SHORT.
         * @param offset  Bytes into each vertex.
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
         * @brief Feed binding @p binding from @p span, a vertex every @p stride bytes from its start.
         *
         * @param binding The binding setAttribute() names.
         * @param span    Where the vertices lie: a buffer's span(), read at each draw as it then holds, or a stream's.
         * @param stride  Bytes from one vertex to the next.
         */
        void setVertexBuffer(uint32_t binding, const BufferSpan& span, uint32_t stride);

        /**
         * @brief Read indices from @p buffer.
         *
         * @param buffer The index buffer: 32-bit unsigned indices for the draws below.
         */
        void setIndexBuffer(const Buffer& buffer);

        /**
         * @brief Draw @p count indices from @p firstIndex, each offset by @p baseVertex.
         *
         * @param mode       The primitive, e.g. GL_TRIANGLES.
         * @param count      Indices drawn.
         * @param firstIndex The first index's place in the index buffer.
         * @param baseVertex Added to every index.
         */
        void drawElementsBaseVertex(
            GLenum mode,
            uint32_t count,
            uint32_t firstIndex,
            int32_t baseVertex
        ) const;

        /**
         * @brief Draw an indexed draw for each command in @p commands.
         *
         * Each command is a DrawElementsIndirectCommand. The indirect binding is left on @p commands' buffer, unless it is empty.
         *
         * @param mode     The primitive, e.g. GL_TRIANGLES.
         * @param commands The commands, tightly packed: a whole number of them.
         */
        void multiDrawElementsIndirect(GLenum mode, const BufferSpan& commands) const;

        /**
         * @brief Draw @p count vertices from @p first, @p instances times.
         *
         * @param mode      The primitive, e.g. GL_TRIANGLES.
         * @param first     The first vertex drawn: where a binding stepped per vertex starts reading; one setDivisor() steps per instance starts at its own first element.
         * @param count     Vertices an instance.
         * @param instances How many: gl_InstanceID counts them from 0.
         */
        void drawArraysInstanced(GLenum mode, uint32_t first, uint32_t count, uint32_t instances) const;

        /**
         * @brief Draw @p draws runs of vertices, run i @p counts[i] from @p firsts[i].
         *
         * @param mode   The primitive, e.g. GL_TRIANGLES.
         * @param firsts Each run's first vertex; never null, but for none.
         * @param counts Each run's vertices; never null, but for none.
         * @param draws  How many runs: the length of @p firsts and of @p counts. None binds or draws nothing.
         */
        void multiDrawArrays(
            GLenum mode,
            const uint32_t* firsts,
            const uint32_t* counts,
            uint32_t draws
        ) const;

    private:
        /// What a binding was last fed from, as setVertexBuffer() set it.
        struct Feed {
            GLuint   buffer  = 0;
            uint32_t offset  = 0;
            uint32_t stride  = 0;
            uint64_t deleted = 0;      ///< How many buffers the library had deleted then: a name since freed may be another buffer.
            bool     set     = false;
        };

    private:
        std::array<Feed, REMEMBERED_FEEDS> m_feeds{};
};

} // namespace Vkm::OpenGL
