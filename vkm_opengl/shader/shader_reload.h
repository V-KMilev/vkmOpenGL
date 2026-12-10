#pragma once

#include <cstdint>

namespace Vkm::OpenGL {

// A shader that holds a program is live from its construction to its destruction. These functions run on the context's thread alone.

/// How many shaders are live, and how far their builds are.
struct ShaderCount {
    uint32_t live      = 0;
    uint32_t compiling = 0;  ///< Not finished by the driver yet.
    uint32_t unchecked = 0;  ///< Compile and link not checked yet, the compiling ones included.
};

/**
 * @brief Count the live shaders, without waiting for any.
 *
 * @return The counts.
 */
ShaderCount countShaders();

/**
 * @brief Check one live shader that the driver has finished and nothing has checked yet.
 *
 * It is for a host that has called ShaderBase::compileInParallel(). On some drivers the check is where a program is really built, and every GL call waits meanwhile, so check a few in each frame, not all at once.
 *
 * @return Whether there was one to check.
 * @throws std::runtime_error When it failed to compile or link. The message says why.
 */
bool checkNextShader();

/**
 * @brief Rebuild each live shader that read a file that changed, or whose folder holds one, since the last call.
 *
 * A file has changed when it was written, added or removed. Each call looks at every file under the root that setShaderSources() gave, on the calling thread. The first call that finds files there only notes them.
 *
 * A shader that no longer compiles keeps its program, and the error is logged. The uniforms of a rebuilt program are back at their initial values: set them again.
 *
 * @return How many shaders were rebuilt.
 */
uint32_t reloadChangedShaders();

} // namespace Vkm::OpenGL
