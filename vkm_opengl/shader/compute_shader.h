#pragma once

#include <cstdint>
#include <string>

#include "vkm_opengl/shader/shader_base.h"

namespace Vkm::OpenGL {

/// A compute program: a folder's compute.shader, run by dispatch().
class ComputeShader : public ShaderBase {
    public:
        /**
         * @brief Build the program from the compute.shader in @p path.
         *
         * @param path The folder holding compute.shader, under the root setShaderSources() gave (shader_sources.h).
         * @throws std::runtime_error When compute.shader or a file it includes cannot be opened, or holds what ShaderSources refuses (shader_sources.h), or, checked as it is built, it failed to compile or link, saying why.
         */
        explicit ComputeShader(const std::string& path);
        ~ComputeShader() override = default;

        ComputeShader(const ComputeShader& other) = delete;
        ComputeShader& operator=(const ComputeShader& other) = delete;

        ComputeShader(ComputeShader && other) = delete;
        ComputeShader& operator=(ComputeShader && other) = delete;

        /**
         * @brief Run the program over a grid of work groups, binding it unless it is in use already.
         *
         * @param numGroupsX Work groups across.
         * @param numGroupsY Work groups down.
         * @param numGroupsZ Work groups deep.
         * @throws std::runtime_error When checked now, at its first use, and it failed to compile or link, saying why.
         */
        void dispatch(uint32_t numGroupsX, uint32_t numGroupsY = 1, uint32_t numGroupsZ = 1) const;
};

} // namespace Vkm::OpenGL
