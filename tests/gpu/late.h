#pragma once

// Work that keeps the GPU busy, for a test of what the CPU may do before the GPU is done.

#include <functional>
#include <string>

#include "vkm_opengl/shader/shader.h"
#include "vkm_opengl/vertex/vertex_array.h"

namespace Vkm::OpenGLTest {

/**
 * @brief A draw of one pixel that takes the GPU as many steps as a test wants.
 *
 * It is a draw, because a software driver runs a dispatch inside the call itself (docs/how-it-works.md, "GPU time").
 */
class LateDraw {
    public:
        /// Make the test's context and a draw that only takes its time.
        LateDraw();

        /**
         * @brief Make the test's context, with a default framebuffer of one pixel, and the draw.
         *
         * @param declarations GLSL before the fragment shader's main().
         * @param statements   GLSL of its main(). The call late() takes the steps and returns 0u, which the compiler cannot know. What it returns must be used, or the compiler drops the steps.
         */
        LateDraw(const std::string& declarations, const std::string& statements);
        ~LateDraw() = default;

        LateDraw(const LateDraw& other) = delete;
        LateDraw& operator=(const LateDraw& other) = delete;

        LateDraw(LateDraw && other) = delete;
        LateDraw& operator=(LateDraw && other) = delete;

        /**
         * @brief Issue the draw.
         *
         * @param steps How many late() takes, each of which needs the one before it.
         */
        void run(int steps);

    private:
        OpenGL::Shader      m_shader;
        OpenGL::VertexArray m_cover{"late cover"};
};

/**
 * @brief Run @p attempt with twice the steps each time, until the GPU's work outlasts the test's own part.
 *
 * The length is found anew each time, because only the machine and what else runs on it say how long the test takes.
 *
 * @param attempt Takes the steps for a LateDraw, from 1 up. It answers false when the GPU was done too early to show anything, before it checks what depends on that. The test fails when no length is enough.
 */
void untilLate(const std::function<bool(int steps)>& attempt);

} // namespace Vkm::OpenGLTest
