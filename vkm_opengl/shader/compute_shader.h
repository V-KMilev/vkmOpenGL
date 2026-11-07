#pragma once

#include <cstdint>
#include <string>

#include "vkm_opengl/shader/shader_base.h"

namespace Vkm::OpenGL {

/// A compute program, built from the compute.shader in a folder.
class ComputeShader : public ShaderBase {
    public:
        /**
         * @brief Build the program from the compute.shader in @p path.
         *
         * @param path The folder that holds compute.shader, under the root that setShaderSources() gave.
         * @throws std::runtime_error When compute.shader or a file it includes cannot be opened, or holds what ShaderSources refuses (shader_sources.h). When the program is checked as it is built (compileInParallel()), also when it does not compile or link. The message says why.
         */
        explicit ComputeShader(const std::string& path);
        ~ComputeShader() override = default;

        ComputeShader(const ComputeShader& other) = delete;
        ComputeShader& operator=(const ComputeShader& other) = delete;

        ComputeShader(ComputeShader && other) = delete;
        ComputeShader& operator=(ComputeShader && other) = delete;

        /**
         * @brief Bind the program, and run it over a grid of work groups.
         *
         * @param numGroupsX Work groups along x.
         * @param numGroupsY Work groups along y.
         * @param numGroupsZ Work groups along z.
         * @throws std::runtime_error When this first use finds that the program does not compile or link. The message says why.
         */
        void dispatch(uint32_t numGroupsX, uint32_t numGroupsY = 1, uint32_t numGroupsZ = 1) const;
};

} // namespace Vkm::OpenGL
