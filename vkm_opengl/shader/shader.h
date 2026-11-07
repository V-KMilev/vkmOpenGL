#pragma once

#include <string>
#include <vector>

#include "vkm_opengl/shader/shader_base.h"

namespace Vkm::OpenGL {

/// A graphics program, built from the vertex.shader and fragment.shader in a folder, and its geometry.shader where it has one.
class Shader : public ShaderBase {
    public:
        /**
         * @brief Build the program from the stages in @p path, with @p defines declared in each.
         *
         * @param path    The folder of stages, under the root that setShaderSources() gave.
         * @param defines Names to define in every stage, after the prelude. Each is a GLSL name that does not begin with VKM_INCLUDED_. The program's label lists them after the folder's name.
         * @throws std::runtime_error When a stage or a file it includes cannot be opened, or holds what ShaderSources refuses (shader_sources.h). When the program is checked as it is built (compileInParallel()), also when a stage does not compile or the program does not link. The message says which, and why.
         */
        explicit Shader(const std::string& path, std::vector<std::string> defines = {});
        ~Shader() override = default;

        Shader(const Shader& other) = delete;
        Shader& operator=(const Shader& other) = delete;

        Shader(Shader && other) = delete;
        Shader& operator=(Shader && other) = delete;

        using ShaderBase::bind;
};

} // namespace Vkm::OpenGL
