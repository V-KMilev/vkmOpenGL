#include "vkm_opengl/shader/shader.h"

#include <utility>

namespace Vkm::OpenGL {

Shader::Shader(const std::string& path, std::vector<std::string> defines)
    : ShaderBase(path, std::move(defines), Pipeline::Graphics) {}

} // namespace Vkm::OpenGL
