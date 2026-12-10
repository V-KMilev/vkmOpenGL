#pragma once

#include <cstdint>

namespace Vkm::OpenGL {

// The live shaders, every ShaderBase that holds a program, from its making to its destruction, for hot reload, counting and checking. The list is the context thread's alone. What a reload rebuilds: docs/how-it-works.md, "Shaders".

/// How many shaders are live, how many the driver is still compiling, and how many are unchecked.
struct ShaderCount {
    uint32_t live      = 0;
    uint32_t compiling = 0;  ///< The driver not yet done with them.
    uint32_t unchecked = 0;  ///< Their compile and link still to check; every one still compiling too.
};

/**
 * @brief Count the live shaders, asking each whether it is ready without waiting for it.
 *
 * For a host showing progress while ShaderBase::compileInParallel() builds them.
 *
 * @return The counts.
 */
ShaderCount countShaders();

/**
 * @brief Check the compile and link of one live shader the driver is done with that nothing has checked yet.
 *
 * With ShaderBase::compileInParallel() on, a program is otherwise checked at its first use, which can come long after startup. On some drivers the asking is where a program is really built, holding every GL call while it is: a host checking a few a frame keeps each frame short where checking all at once is one long frozen frame.
 *
 * @return Whether there was one.
 * @throws std::runtime_error When it failed to compile or link, saying why.
 */
bool checkNextShader();

/**
 * @brief Recompile each live shader that read a file under the root setShaderSources() gave (shader_sources.h) written, added or removed since the last call, or whose folder holds one.
 *
 * Walks every file under the root for its write time, on the calling thread, passing over a folder it may not read. A call that finds files under a root the last such call did not walk only notes them, rebuilding nothing. A shader whose source no longer compiles keeps its previous program and logs the error; the files that build read are the ones then watched, so a fix is seen in whichever is changed. A rebuilt program's uniforms start at their initial values, for its owner to set again; the next set of each is sent, whatever the old program held.
 *
 * @return Number of shaders recompiled; 0 when no file they read changed, as on such a call, or with no root set.
 */
uint32_t reloadChangedShaders();

} // namespace Vkm::OpenGL
