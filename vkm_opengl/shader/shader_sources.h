#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace Vkm::OpenGL {

/// The files #include may nest below a stage: as deep as C++'s preprocessor, which GLSL's follows, takes #include files (its implementation limits). Each is a frame of the reading thread's stack, so an include deeper is refused rather than running the stack out.
constexpr uint32_t MOST_NESTED_INCLUDES = 256;

/**
 * @brief Where programs are read from, and what every stage starts with.
 *
 * The preprocessor refuses a file, naming it and the line, that holds what a driver would cut a stage at, or read otherwise than the preprocessor reads lines and comments: a NUL; a CR but one ending a line; outside a comment, a byte past ASCII, or a quote but in an #include's path; a block comment begun after code and not closed on its line, or one never closed. An #include's path is quoted, only blanks and comments follow it, and it nests at most MOST_NESTED_INCLUDES files below the stage. A byte order mark opening a file is dropped. Every #include is read, in a conditional group the compile skips too. A file closes every conditional group it opens and no other, as it is inlined in a guard, an #ifndef group its directives would otherwise pair with. A check after the guard stops the compile at the include where the compile takes the check before having compiled the file to its end, as it does where it takes the include of a file whose one fault is a stray #else; a file that breaks the rule is otherwise not checked, and may compile without a word.
 */
struct ShaderSources {
    std::filesystem::path root;      ///< A program's folder is named from here: Shader("sky") reads root/sky/, and reloadChangedShaders() watches it. Empty: the working directory, with no reload.
    std::filesystem::path includes;  ///< The folder under the root an #include is read from when the including file's own folder has no file of that name; empty: its own folder alone.
    std::string           prelude;   ///< GLSL declarations every stage takes after its #version line, which is GLSL_VERSION's (version.h): values the consumer's code holds (array capacities, grid sizes), so no shader file copies them. GLSL takes an #extension only before them, so one a stage needs goes at the prelude's start.
};

/**
 * @brief Set where programs are read from and what every stage starts with, while no program lives: before the first is made, or once every one is gone.
 *
 * Applies to graphics and compute stages alike.
 *
 * @param sources The root, the include folder and the prelude. The prelude's lines are written as a file's are, each ended by a newline, and a last one a backslash ends by another, so what follows stands on lines of its own. A prelude holds no #include, nor what ShaderSources refuses in a file.
 */
void setShaderSources(ShaderSources sources);

} // namespace Vkm::OpenGL
