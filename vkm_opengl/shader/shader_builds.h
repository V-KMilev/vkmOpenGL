#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>

namespace Vkm::OpenGL {

// A shader that holds a program is live from its construction to its destruction. These functions run on the context's thread, and lookAtShaderFiles() on any.
//
// To build shaders while a loading screen is drawn:
//
//   1. Call compileInParallel() after load(). Where it answers false, each shader is built as it is made, and nothing is left to start or check.
//   2. Make the shaders that the screen draws with, and call checkNextShader() until it answers false.
//   3. Make the others. In each frame, call startNextShader() a few times, until it answers false.
//   4. Then call checkNextShader() a few times in each frame, until countShaders() finds none unchecked.
//
// The first use of a shader that is not checked yet waits until the driver compiles none, so the screen's own come first.

/**
 * @brief Let the driver compile and link shaders on threads of its own, if it can.
 *
 * Call it after each load(), before the shaders are made.
 *
 * @return Whether the driver now compiles in parallel. False when it has no parallel_shader_compile extension, and a shader is then still checked as it is built.
 */
bool compileInParallel();

/// How many shaders are live, and how far their builds are.
struct ShaderCount {
    uint32_t live      = 0;
    uint32_t compiling = 0;  ///< The driver compiles or links them now.
    uint32_t unchecked = 0;  ///< Compile and link not checked yet, the compiling ones included.
};

/**
 * @brief Count the live shaders, without waiting for any.
 *
 * @return The counts.
 */
ShaderCount countShaders();

/**
 * @brief Give the driver one live shader that it does not have yet, to compile and link.
 *
 * Taking one can hold a driver up while it compiles others, so give it a few in each frame, not all at once.
 *
 * @return Whether there was one to give.
 */
bool startNextShader();

/**
 * @brief Check one live shader, unless the driver still compiles any.
 *
 * One that was never started is built here, alone. On some drivers the check is where a program is really built, and every GL call waits meanwhile, so check a few in each frame, not all at once.
 *
 * @return Whether it checked one. countShaders() says how many are left.
 * @throws std::runtime_error When it failed to compile or link. The message says why.
 */
bool checkNextShader();

/// What lookAtShaderFiles() found, for reloadChangedShaders() to compare.
struct ShaderFiles {
    std::string                                                      root;    ///< The folder it looked in, as setShaderSources() gave it.
    std::unordered_map<std::string, std::filesystem::file_time_type> writes;  ///< When each file under the root was last written, by path. Empty when there is no root, or when the look was cut short.
};

/**
 * @brief Look up when each file under the root that setShaderSources() gave was last written.
 *
 * It asks the disk about every file there, which can take longer than a frame has to spare. It makes no OpenGL call and touches no shader, so any thread may call it, but not while setShaderSources() runs.
 *
 * @return What it found.
 */
ShaderFiles lookAtShaderFiles();

/**
 * @brief Rebuild each live shader that read a file that changed, or whose folder holds one, since the look before.
 *
 * A file has changed when it was written, added or removed. The first look that finds files under a root is only noted.
 *
 * A shader that no longer compiles keeps its program, and the error is logged. The uniforms of a rebuilt program are back at their initial values: set them again.
 *
 * @param now The latest look. A host with no other thread to look on passes lookAtShaderFiles() itself.
 * @return How many shaders were rebuilt.
 */
uint32_t reloadChangedShaders(ShaderFiles now);

} // namespace Vkm::OpenGL
