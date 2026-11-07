#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "vkm_opengl/shader/shader_sources.h"

namespace Vkm::OpenGL {

/// Where programs are read from, as setShaderSources() last set it.
const ShaderSources& shaderSources();

/**
 * @brief Whether each of @p defines is a define Shader takes: a guard, which with the library's asserts off logs the first that is not.
 *
 * @param program The program's folder, as its constructor is given it: what the log names.
 * @param defines Its defines, as Shader says.
 * @return Whether the program is to be made.
 */
[[nodiscard]] bool definesHeld(const std::string& program, const std::vector<std::string>& defines);

/**
 * @brief Load a shader stage from disk with `#version` and the prelude prepended, @p defines declared and `#include "name.glsl"` directives resolved.
 *
 * Core GLSL has no `#include`, so each is inlined where it stands, every time, in a guard named for its source number (`VKM_INCLUDED_2`) and defined at the copy's end: which copy compiles is the driver's, by the groups it takes, which are not read here; an include of a file still being read inlines nothing, so a cycle ends. A check follows each copy, an `#ifndef` of the guard's name holding an `#error`: what it stops is ShaderSources'. The guard's `#ifndef` and `#endif` and the check's `#error` are numbered as the include's line. A name is read beside the including file where it is there, else from the include folder (ShaderSources). Lines are read as GLSL reads them (a backslash ending a line joins the next, a comment is a blank) and written ending in LF, an include's directive as a comment, and each `#include` the stage holds, a comment's too, as `# include`; what a file may hold is ShaderSources'. `#line` numbers each file's lines as in it, its source number its place in @p read from 1, the lines before it 0: at its start, and from its first include on, after each line whose code holds a `#`, as each include and every line ending a group does. So, where every file's groups balance, a driver numbers each line as in its file, but may number otherwise one in or ending a group the compile skips, from a file's first include on.
 *
 * @param filePath The stage's file; a relative path is read from the working directory.
 * @param defines  The program's defines, each one definesHeld() took, declared by `#define` after the prelude, in order.
 * @param read     Given each file the stage reads that it does not hold yet, named as canonicalPath() names it, as it comes to it: its own and each include, one that cannot be opened among them, so a reload knows them even when this throws. A program's stages share it, so a file has one number in all of them.
 * @return The stage source, ready to compile.
 * @throws std::runtime_error When the stage or a file it includes cannot be opened, naming the file, and for an include the file whose #include names it; or when one holds what ShaderSources refuses (shader_sources.h), naming the file and the line.
 */
std::string preprocessShaderSource(
    const std::string& filePath,
    const std::vector<std::string>& defines,
    std::vector<std::string>& read
);

/// @p path as the files a stage read are named: canonical, or as given where it cannot be made so.
std::string canonicalPath(const std::filesystem::path& path);

} // namespace Vkm::OpenGL
