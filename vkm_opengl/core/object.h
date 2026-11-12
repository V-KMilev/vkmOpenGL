#pragma once

#include <cstdint>
#include <string>

#include "vkm_opengl/core/gl.h"

namespace Vkm::OpenGL {

/**
 * @brief The base of every class that owns a GL object.
 *
 * It holds the number GL knows the object by, its name, and deletes it.
 *
 * An object moved from is empty. While any object holds a name, load() loads no other context.
 */
class Object {
    public:
        /// Each value is the one glObjectLabel takes.
        enum class Kind : GLenum {
            Buffer      = GL_BUFFER,
            Texture     = GL_TEXTURE,
            VertexArray = GL_VERTEX_ARRAY,
            FrameBuffer = GL_FRAMEBUFFER,
            Sampler     = GL_SAMPLER,
            Program     = GL_PROGRAM,
        };

        virtual ~Object();

        Object(const Object& other) = delete;
        Object& operator=(const Object& other) = delete;

        Object(Object && other) noexcept;
        Object& operator=(Object && other) noexcept;

        /**
         * @brief The name GL knows the object by.
         *
         * @return 0 for an empty object: one made by default, moved from, or made from arguments its constructor refused.
         */
        uint32_t id() const { return m_id; }

    protected:
        /// Make an empty object of @p kind.
        explicit Object(Kind kind);

        /**
         * @brief Take ownership of @p id, a name just made, and delete the name held before.
         *
         * @param id    Not 0, which GL gives when no context is current. It must be of the kind given to the constructor.
         * @param label The name a GPU debugger shows. Empty for none. One longer than GL takes keeps its last GL_MAX_LABEL_LENGTH - 1 characters.
         * @return Whether the object now holds @p id. With the library's asserts off, false for 0, and the object keeps the name it had.
         */
        [[nodiscard]] bool adopt(uint32_t id, const std::string& label = {});

        /**
         * @brief Check that the object holds a name, for a call that needs one.
         *
         * @param call The call's name for the log, from `__func__`.
         * @return Whether the call may go on. On false, it must do nothing.
         */
        [[nodiscard]] bool named(const char* call) const;

    private:
        /// Delete the name, if the object holds one.
        void release() noexcept;

    private:
        Kind     m_kind = Kind::Buffer;
        uint32_t m_id   = 0;
};

} // namespace Vkm::OpenGL
