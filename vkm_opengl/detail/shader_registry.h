#pragma once

namespace Vkm::OpenGL {

class ShaderBase;

/// Add @p shader to the live shaders (shader_reload.h), last; its constructor's last step.
void registerShader(ShaderBase& shader);

/// Take @p shader out of the live shaders, if it is one; its destructor's first step.
void unregisterShader(const ShaderBase& shader);

/// Whether any shader is live, asked of no program.
bool anyShaderLive();

} // namespace Vkm::OpenGL
