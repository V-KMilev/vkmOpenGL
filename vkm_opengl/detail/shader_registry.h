#pragma once

namespace Vkm::OpenGL {

class ShaderBase;

/// Add @p shader to the end of the list of live shaders, as the last step of its constructor.
void registerShader(ShaderBase& shader);

/// Take @p shader out of the list, if it is there, as the first step of its destructor.
void unregisterShader(const ShaderBase& shader);

/**
 * @brief Whether any shader is live.
 *
 * It makes no GL call.
 */
bool anyShaderLive();

/**
 * @brief Wait until the driver compiles no program.
 *
 * Call it before asking whether one compiled or linked. One driver corrupted its heap when it was asked while it compiled others.
 *
 * A wait longer than a second is logged once and goes on.
 */
void waitForCompiles();

} // namespace Vkm::OpenGL
