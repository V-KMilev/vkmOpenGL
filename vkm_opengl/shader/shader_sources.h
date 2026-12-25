#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace Vkm::OpenGL {

constexpr uint32_t MOST_NESTED_INCLUDES = 256;  ///< How many files deep an #include may nest below a stage: as deep as the C++ standard asks a compiler to take.

/**
 * @brief Where programs are read from, what every stage starts with, and what a shader file may hold.
 *
 * A file that drivers would read in different ways is refused, with its name and the line. These are refused:
 *
 * - a NUL, and a CR that does not end a line;
 * - outside a comment, a byte past ASCII, and a quote that is not around an #include's path;
 * - a block comment that begins after code and is not closed on its line, and one that is never closed;
 * - an #include whose path is not quoted, or that is followed by anything but blanks and comments;
 * - an #include nested more than MOST_NESTED_INCLUDES files below the stage.
 *
 * Every #include is read, even one in a conditional group that the compile skips.
 *
 * A file must close every conditional group (#if to #endif) that it opens, and no other, because each include is copied inside an #ifndef guard. A check after each copy stops the compile, at the #include's line, when the compile did not read the file to its end. It always finds a file whose one fault is a stray #else, when the compile takes the include, but not every file that breaks the rule.
 */
struct ShaderSources {
    std::filesystem::path root;      ///< The folder that holds the programs' folders: Shader("sky") reads root/sky/. When empty, a program's folder is found from the working directory, and nothing is reloaded.
    std::filesystem::path includes;  ///< A folder under the root. An #include is read from here when the including file's own folder has no file of that name. Empty for none.
    std::string           prelude;   ///< GLSL that every stage starts with, after its #version line. Start it with any #extension a stage needs, as GLSL takes none after a declaration.
};

/**
 * @brief Set where programs are read from and what every stage starts with, graphics and compute alike.
 *
 * Call it while no program lives.
 *
 * @param sources The prelude may hold no #include, and nothing that ShaderSources refuses in a file.
 */
void setShaderSources(ShaderSources sources);

} // namespace Vkm::OpenGL
