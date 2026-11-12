#pragma once

#include <cstdint>
#include <string>

#include "vkm_opengl/core/gl.h"

namespace Vkm::OpenGL {

/**
 * @brief The base of every object OpenGL names: it owns the name, from its making to its deletion.
 *
 * A subclass makes the name and hands it over with adopt(); the name is deleted with the object, or when the subclass adopts a new one, and load() loads no other context while it is held. Never copied; a move takes the name, and the object moved from deletes nothing. Kinds bind in no common way, so a class that binds declares its own call.
 */
class Object {
    public:
        /// What it is, as glObjectLabel names it: each kind the library makes.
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
         * @brief The name GL knows it by.
         *
         * @return Its name; 0 for an object made by default or of what its header rules out, or once moved from.
         */
        uint32_t id() const { return m_id; }

    protected:
        /// An object of @p kind with no name yet.
        explicit Object(Kind kind);

        /**
         * @brief Own @p id, just made, in place of the name held before, which is deleted.
         *
         * @param id    The new name, of the kind the constructor named; not 0, which GL makes with no context current.
         * @param label What a debugger shows it as, cut to its last GL_MAX_LABEL_LENGTH - 1 characters, the most GL takes, so a path keeps its file's name; empty labels it nothing.
         * @return Whether it holds @p id: with the library's asserts off, false for 0, the name before kept.
         */
        [[nodiscard]] bool adopt(uint32_t id, const std::string& label = {});

        /**
         * @brief Whether it holds a name: the guard of a call on it that needs one, which on an object holding none does nothing.
         *
         * @param call The call guarded, as `__func__` names it: with the library's asserts off, logged with the kind.
         * @return Whether the call is to go on.
         */
        [[nodiscard]] bool named(const char* call) const;

    private:
        /// Delete the name held, if any.
        void release() noexcept;

    private:
        Kind     m_kind = Kind::Buffer;
        uint32_t m_id   = 0;
};

} // namespace Vkm::OpenGL
