#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "vkm_opengl/shader/shader_sources.h"

namespace Vkm::OpenGL {

/// Where programs are read from, as setShaderSources() last set it.
const ShaderSources& shaderSources();

/**
 * @brief Check that each of @p defines is one that Shader's constructor takes (VKM_GUARD).
 *
 * @param program The program's folder, for the log.
 * @param defines The program's defines.
 * @return Whether the program may be made.
 */
[[nodiscard]] bool definesHeld(const std::string& program, const std::vector<std::string>& defines);

/**
 * @brief Load a shader stage from disk, and make it ready to compile.
 *
 * Core GLSL has no `#include`, so each included file is copied in, in a guard. docs/how-it-works.md, "What the driver compiles", shows the result, and ShaderSources says what a file may hold.
 *
 * @param filePath The stage's file. A relative path starts at the working directory.
 * @param defines  Each one that definesHeld() took. Written as `#define` lines, in order.
 * @param read     Takes the canonicalPath() of each file the stage reads, once. A file is added before it is opened, and a missing include at each place it is looked for, so a reload knows it even when this throws. Share the list between a program's stages: a file's number is its place in it, from 1.
 * @return The stage's source, ready to compile.
 * @throws std::runtime_error When a file cannot be opened, or holds what ShaderSources refuses. The message names the file, and the file that includes it or the line.
 */
std::string preprocessShaderSource(
    const std::string& filePath,
    const std::vector<std::string>& defines,
    std::vector<std::string>& read
);

/// The canonical form of @p path, or @p path as given when it has none.
std::string canonicalPath(const std::filesystem::path& path);

} // namespace Vkm::OpenGL
