#define VKM_LOG_CATEGORY "SHADER"

#include "vkm_opengl/detail/shader_preprocess.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "vkm_log/assert.h"

#include "vkm_opengl/core/version.h"
#include "vkm_opengl/detail/shader_registry.h"

namespace fs = std::filesystem;

namespace Vkm::OpenGL {

namespace {

ShaderSources& heldSources() {
    // C++ does not say in what order two files make their statics.
    static ShaderSources s_sources;
    return s_sources;
}

/// A line as GLSL reads it, where a backslash at the end joins the next line to it.
struct Line {
    std::string text;       ///< Joined, without the backslashes and newlines between.
    std::string code;       ///< The text with every comment blanked out. Each character keeps its offset.
    std::string written;    ///< The lines as they were read, each with a newline at its end.
    uint32_t    first = 0;  ///< The number of its first line in its file.
    uint32_t    last  = 0;  ///< The number of its last line.
};

/// An #include as GLSL would read one: a '#' first in the line's code, the name include, then a path in quotes.
struct Include {
    size_t      sign = 0;  ///< Where the '#' is.
    size_t      end  = 0;  ///< Just past the closing quote.
    std::string path;
};

/// Where an #include stands. Empty for the stage's own file.
struct Includer {
    fs::path    file;      ///< The file that holds the #include.
    std::string source;    ///< That file's source number.
    uint32_t    line = 0;  ///< The first line of the #include.
};

constexpr const char* BLANKS = " \t";
constexpr const char* NAME   = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_";
constexpr const char* GUARD  = "VKM_INCLUDED_";  ///< An include's guard is this and the included file's source number.

/// The error for a text that is refused. @p where names the file or the prelude.
std::runtime_error refused(const std::string& where, uint32_t line, const std::string& what) {
    return std::runtime_error(where + ", line " + std::to_string(line) + ": " + what);
}

bool readLine(std::istream& in, const std::string& where, Line& line) {
    line.text.clear();
    line.written.clear();
    line.first = line.last + 1;
    std::string part;
    while (std::getline(in, part)) {
        ++line.last;
        // GL reads a stage only up to its first NUL.
        if (part.find('\0') != std::string::npos) throw refused(where, line.first, "a NUL byte");
        // An editor may write a byte order mark at the start of a file.
        if (line.last == 1 && part.compare(0, 3, "\xEF\xBB\xBF") == 0) part.erase(0, 3);
        // Otherwise Mesa numbers a continued line that ends in CR LF one short, when the lines before it end in LF.
        if (!part.empty() && part.back() == '\r') part.pop_back();
        // Mesa ends a line at any other CR, and a `//` comment with it. NVIDIA does not.
        if (part.find('\r') != std::string::npos) throw refused(where, line.first, "a CR that ends no line");
        line.written += part + '\n';
        const bool joins = !part.empty() && part.back() == '\\';
        if (joins) part.pop_back();
        line.text += part;
        if (!joins) return true;
    }
    if (line.last < line.first) return false;
    // The last line ends in a backslash, which must not join it to the line written after it.
    line.written += '\n';
    return true;
}

/// Sets the line's code. @p commentOpenedOn holds the line that a still open block comment began on.
void readCode(Line& line, std::optional<uint32_t>& commentOpenedOn, const std::string& where) {
    std::string& code = line.code = line.text;
    bool hasCode = false;
    for (size_t at = 0; at < code.size(); ++at) {
        const size_t from = at;
        if (commentOpenedOn) {
            if (code.compare(at, 2, "*/") == 0) {
                commentOpenedOn.reset();
                ++at;
            }
        } else if (code.compare(at, 2, "//") == 0) {
            at = code.size() - 1;
        } else if (code.compare(at, 2, "/*") == 0) {
            commentOpenedOn = line.first;
            ++at;
        } else {
            hasCode = hasCode || std::string_view(BLANKS).find(code[at]) == std::string_view::npos;
            continue;
        }
        code.replace(from, at + 1 - from, at + 1 - from, ' ');
    }
    // In a group that the compile skips, Mesa opens such a comment and NVIDIA does not. A #line written after the line would fall inside it.
    if (commentOpenedOn && hasCode) {
        throw refused(where, line.first, "a /* */ comment begun after code and not closed on its line");
    }
    // Mesa ends a stage without a word at a byte past ASCII in code it compiles.
    const auto pastAscii = [](char c) { return static_cast<unsigned char>(c) > 0x7F; };
    if (std::any_of(code.begin(), code.end(), pastAscii)) {
        throw refused(where, line.first, "a byte past ASCII outside a comment");
    }
}

std::optional<Include> includeIn(const Line& line, const std::string& where) {
    const std::string& code = line.code;

    const size_t sign = code.find_first_not_of(BLANKS);
    if (sign == std::string::npos || code[sign] != '#') return std::nullopt;
    const size_t name = std::min(code.find_first_not_of(BLANKS, sign + 1), code.size());
    const size_t past = std::min(code.find_first_not_of(NAME, name), code.size());
    if (code.compare(name, past - name, "include") != 0) return std::nullopt;
    const size_t open   = code.find_first_not_of(BLANKS, past);
    const bool   quoted = open != std::string::npos && code[open] == '"';
    const size_t close  = quoted ? code.find('"', open + 1) : std::string::npos;
    if (close == std::string::npos) throw refused(where, line.first, "an #include without a quoted path");
    if (code.find_first_not_of(BLANKS, close + 1) != std::string::npos) {
        throw refused(where, line.first, "an #include followed by code");
    }
    return Include{sign, close + 1, code.substr(open + 1, close - open - 1)};
}

/// Reads the lines of a file or of the prelude, and refuses what ShaderSources refuses. Calls @p take with each line, and with its #include if it is one.
template <typename Take>
void readText(std::istream& in, const std::string& where, const Take& take) {
    Line line;
    std::optional<uint32_t> commentOpenedOn;
    while (readLine(in, where, line)) {
        readCode(line, commentOpenedOn, where);
        const std::optional<Include> include = includeIn(line, where);
        // A driver reads a comment's mark inside quotes as text, and readCode() does not. GLSL has no strings, so no other quote is needed.
        if (!include && line.code.find_first_of("\"'") != std::string::npos) {
            throw refused(
                where,
                line.first,
                "a quote outside a comment, which only an #include's path, first in its line, may hold"
            );
        }
        take(line, include);
    }
    if (commentOpenedOn) throw refused(where, *commentOpenedOn, "a /* */ comment never closed");
}

fs::path includedFile(const fs::path& includer, const std::string& name) {
    const fs::path beside = includer.parent_path() / name;
    std::error_code ec;
    if (heldSources().includes.empty() || fs::exists(beside, ec)) return beside;
    return heldSources().root / heldSources().includes / name;
}

void resolveIncludes(
    const fs::path& filePath,
    const Includer& includer,
    std::vector<std::string>& reading,
    std::vector<std::string>& read,
    std::ostream& out
) {
    const std::string key = canonicalPath(filePath);
    // This file is still being read, so a cycle ends here.
    if (std::find(reading.begin(), reading.end(), key) != reading.end()) return;
    // The file's number, for #line and for its guard's name. 0 is the prelude's.
    const auto known  = std::find(read.begin(), read.end(), key);
    const auto source = std::to_string(known - read.begin() + 1);
    if (known == read.end()) read.push_back(key);

    std::error_code ec;
    // With libstdc++ a folder opens and reads as no lines, and opening a FIFO waits for a writer.
    const bool regular = fs::is_regular_file(filePath, ec);
    // Read as text, Windows drops a CR before each LF and ends a file at a Ctrl-Z.
    std::ifstream in;
    if (regular) in.open(filePath, std::ios::binary);
    if (!in.is_open()) {
        const std::string file = "'" + filePath.string() + "'";
        if (includer.file.empty()) throw std::runtime_error("Shader stage " + file + " cannot be opened");
        throw std::runtime_error(
            "Shader include " + file + ", named in '" + includer.file.string() + "', cannot be opened"
        );
    }

    // The driver decides which copy counts: the first that it compiles to the end defines the guard, and the guard skips the others.
    const std::string guard = GUARD + source;
    const std::string named = "#line " + std::to_string(includer.line) + " " + includer.source + "\n";
    if (!includer.file.empty()) out << named << "#ifndef " << guard << "\n";
    out << "#line 1 " << source << "\n";
    reading.push_back(key);
    const std::string where = "Shader file '" + filePath.string() + "'";
    bool included = false;
    const auto write = [&](const Line& line, const std::optional<Include>& include) {
        if (include) {
            if (reading.size() > MOST_NESTED_INCLUDES) {
                const std::string most = std::to_string(MOST_NESTED_INCLUDES);
                throw refused(where, line.first, "an #include nested past " + most + " files below the stage");
            }
            // The directive is kept as a `//` comment. What stands before its '#' may close a block comment.
            const size_t sign = include->sign;
            out << line.text.substr(0, sign) << "// " << line.text.substr(sign, include->end - sign) << "\n";
            const Includer here{filePath, source, line.first};
            resolveIncludes(includedFile(filePath, include->path), here, reading, read, out);
            included = true;
        } else {
            out << line.written;
        }
        // In a group that the compile skips, a driver counts lines but reads no #line, so one follows each line that may end a group. Before the first include the lines are written one for one and need none.
        if (included && line.code.find('#') != std::string::npos) {
            out << "#line " << line.last + 1 << " " << source << "\n";
        }
    };
    readText(in, where, write);
    reading.pop_back();
    if (includer.file.empty()) return;
    // What ShaderSources calls the check after each copy.
    out << "#define " << guard << "\n" << named << "#endif\n#ifndef " << guard << "\n" << named;
    out << "#error the conditional groups of the file included here do not balance\n#endif\n";
}

} // namespace

const ShaderSources& shaderSources() {
    return heldSources();
}

void setShaderSources(ShaderSources sources) {
    if (!VKM_GUARD(!anyShaderLive(), "shader sources set while a program lives")) return;
    const std::string where = "The prelude";
    std::istringstream in(sources.prelude);
    std::string written;
    std::string refusal;
    try {
        readText(in, where, [&where, &written](const Line& line, const std::optional<Include>& include) {
            if (include) throw refused(where, line.first, "an #include");
            written += line.written;
        });
        sources.prelude = std::move(written);
    } catch (const std::runtime_error& error) {
        refusal = error.what();
    }
    if (!VKM_GUARD(refusal.empty(), "%s", refusal.c_str())) return;
    heldSources() = std::move(sources);
}

bool definesHeld(const std::string& program, const std::vector<std::string>& defines) {
    for (size_t at = 0; at < defines.size(); ++at) {
        const std::string& name = defines[at];
        // Other text could join the next line to its own, or end the stage at a NUL. A name like a guard's would skip an include and its check.
        const bool isName = !name.empty() && name.find_first_not_of(NAME) == std::string::npos
            && (name[0] < '0' || name[0] > '9');
        const bool guards = name.rfind(GUARD, 0) == 0;
        const bool held   = VKM_GUARD(
            isName && !guards,
            "shader '%s': define %zu, '%s', is not a GLSL name, or begins %s, as an include's guard does",
            program.c_str(),
            at,
            name.c_str(),
            GUARD
        );
        if (!held) return false;
    }
    return true;
}

std::string preprocessShaderSource(
    const std::string& filePath,
    const std::vector<std::string>& defines,
    std::vector<std::string>& read
) {
    std::ostringstream out;
    out << "#version " << GLSL_VERSION << " core\n" << heldSources().prelude;
    for (const std::string& name : defines) out << "#define " << name << "\n";
    std::vector<std::string> reading;
    resolveIncludes(fs::path(filePath), Includer{}, reading, read, out);
    // Mesa's shader cache finds a stage that holds "#include", even in a comment, by its preprocessed text, which an added #error does not change. It does not see one with a space after the '#'.
    const std::string written   = out.str();
    const std::string directive = "#include";
    std::string stage;
    size_t from = 0;
    for (size_t at = written.find(directive); at != std::string::npos; at = written.find(directive, at + 1)) {
        stage.append(written, from, at + 1 - from).push_back(' ');
        from = at + 1;
    }
    stage.append(written, from);
    return stage;
}

std::string canonicalPath(const fs::path& path) {
    std::error_code ec;
    const fs::path canonical = fs::weakly_canonical(path, ec);
    return ec ? path.string() : canonical.string();
}

} // namespace Vkm::OpenGL
