#include "vkm_opengl/shader/compute_shader.h"

#include "vkm_opengl/detail/error_handle.h"

namespace Vkm::OpenGL {

ComputeShader::ComputeShader(const std::string& path)
    : ShaderBase(path, {}, Pipeline::Compute) {}

void ComputeShader::dispatch(uint32_t numGroupsX, uint32_t numGroupsY, uint32_t numGroupsZ) const {
    if (!named(__func__)) return;
    bind();
    VKM_OPENGL_CHECK(glDispatchCompute(numGroupsX, numGroupsY, numGroupsZ));
}

} // namespace Vkm::OpenGL
