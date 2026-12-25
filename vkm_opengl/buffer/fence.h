#pragma once

#include <cstdint>

#include "vkm_opengl/core/gl.h"

namespace Vkm::OpenGL {

/**
 * @brief A mark in the commands that tells the CPU when the GPU has finished everything issued before it.
 *
 * While a fence holds a mark, load() loads no other context.
 */
class Fence {
    public:
        Fence() = default;
        ~Fence();

        Fence(const Fence& other) = delete;
        Fence& operator=(const Fence& other) = delete;

        Fence(Fence && other) noexcept;
        Fence& operator=(Fence && other) noexcept;

        /// Mark the commands issued so far, and drop any earlier mark.
        void place();

        /**
         * @brief Whether the GPU has finished the marked commands.
         *
         * It does not wait, and drops a mark that has passed. While the marked commands run, it also sends them to the GPU, so a caller that keeps asking gets its yes with no flush of its own.
         *
         * @return True when nothing is marked too. False while the commands run, and once from a check that failed, which logs an error and drops the mark. A later check then answers true, though the commands may not have finished.
         */
        bool passed();

        /**
         * @brief Wait until the GPU has finished the marked commands, then drop the mark.
         *
         * A wait longer than a second is logged once and goes on. One that fails, e.g. with no context current, is logged and ends.
         */
        void wait();

        /// Whether commands are marked that are not known to have finished.
        bool pending() const { return m_sync != nullptr; }

    private:
        /// Delete the mark, if any.
        void release() noexcept;

    private:
        GLsync m_sync = nullptr;
};

} // namespace Vkm::OpenGL
