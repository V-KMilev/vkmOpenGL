#pragma once

namespace Vkm::OpenGL {

class ShaderBase;

/// Add @p shader to the end of the list of live shaders, as the last step of its constructor.
void registerShader(ShaderBase& shader);

/// Take @p shader out of the list, if it is there, as the first step of its destructor.
void unregisterShader(const ShaderBase& shader);

/// Whether any shader is live. It makes no GL call.
bool anyShaderLive();

} // namespace Vkm::OpenGL
