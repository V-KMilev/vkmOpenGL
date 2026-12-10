#pragma once

#include <cstdint>

#include "vkm_opengl/core/gl.h"

namespace Vkm::OpenGL {

/**
 * @brief A point in the command stream the CPU can ask the GPU about: whether everything issued before it has finished.
 *
 * Owns its GL sync object; holds none until place(), and load() loads no other context while it holds one, as while an Object holds a name.
 */
class Fence {
    public:
        Fence() = default;
        ~Fence();

        Fence(const Fence& other) = delete;
        Fence& operator=(const Fence& other) = delete;

        Fence(Fence && other) noexcept;
        Fence& operator=(Fence && other) noexcept;

        /// Mark the commands issued so far, dropping any earlier mark.
        void place();

        /**
         * @brief Whether the marked commands have finished, without waiting; a fence that has is let go.
         *
         * Each check flushes what is issued, so the marked commands reach the GPU. A check that fails, as with no context current, is logged and lets the fence go: a later check answers true, as for no mark, though the commands may not have finished.
         *
         * @return True when they have, or none are marked; false while they run, and on the check that failed.
         */
        bool passed();

        /**
         * @brief Wait until the marked commands have finished, then let the fence go.
         *
         * A wait that fails, as with no context current, is logged, and so, once, is one still waiting after a second.
         */
        void wait();

        /// Whether it marks commands not yet known to have finished.
        bool pending() const { return m_sync != nullptr; }

    private:
        /// Delete the sync object, if any.
        void release() noexcept;

    private:
        GLsync m_sync = nullptr;
};

} // namespace Vkm::OpenGL
