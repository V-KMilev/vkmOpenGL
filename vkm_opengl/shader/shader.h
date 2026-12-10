#pragma once

#include <string>
#include <vector>

#include "vkm_opengl/shader/shader_base.h"

namespace Vkm::OpenGL {

/// A graphics program: a folder's vertex.shader and fragment.shader, and its geometry.shader where it has one.
class Shader : public ShaderBase {
    public:
        /**
         * @brief Build the program from the stages in @p path, declaring @p defines in each.
         *
         * @param path    The folder of stages, under the root setShaderSources() gave (shader_sources.h).
         * @param defines Each a GLSL name (letters, digits and underscores, not first a digit) that does not begin VKM_INCLUDED_, as the include guards do, declared in every stage after the prelude, so one folder makes each variant of a program; the program's label names them after the folder's, cut to the most GL takes, as Object::adopt() says.
         * @throws std::runtime_error When a stage's file or one it includes cannot be opened, or holds what ShaderSources refuses (shader_sources.h), or, checked as it is built, a stage failed to compile or the program to link, saying which and why.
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
