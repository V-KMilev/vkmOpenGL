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
    // Made on first use, in no order against another file's statics.
    static ShaderSources s_sources;
    return s_sources;
}

// A line as GLSL reads it: a backslash ending a line joins the next to it before anything else is read.
struct Line {
    std::string text;       ///< Joined: each backslash ending a line gone, with its newline.
    std::string code;       ///< The text with each comment blanked, offset for offset.
    std::string written;    ///< As read, each of its lines ended by a newline.
    uint32_t    first = 0;  ///< Its first line's number in what is read.
    uint32_t    last  = 0;  ///< Its last line's number.
};

// An #include as GLSL would read one: '#' first in a line's code, the name include, then a quoted path.
struct Include {
    size_t      sign = 0;  ///< Where its '#' stands.
    size_t      end  = 0;  ///< Just past its path's closing quote.
    std::string path;      ///< The name between the quotes.
};

// Where an #include stands: empty for the stage itself.
struct Includer {
    fs::path    file;      ///< The file that names it.
    std::string source;    ///< That file's source number.
    uint32_t    line = 0;  ///< The include's first line in it.
};

constexpr const char* BLANKS = " \t";
constexpr const char* NAME   = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_";
constexpr const char* GUARD  = "VKM_INCLUDED_";  ///< An include's guard: this, then its source number.

// What a refusal says: where names the text read, a file or the prelude.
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
        // GL reads a stage up to its first NUL, so the rest would be cut without a word.
        if (part.find('\0') != std::string::npos) throw refused(where, line.first, "a NUL byte");
        // An editor may open a file with a byte order mark: not ASCII, it would be refused as code.
        if (line.last == 1 && part.compare(0, 3, "\xEF\xBB\xBF") == 0) part.erase(0, 3);
        // A stage's lines all end alike: Mesa numbers a CR LF continuation one line short after LF lines.
        if (!part.empty() && part.back() == '\r') part.pop_back();
        // Mesa ends a line at any other CR, a `//` comment with it, and NVIDIA does not.
        if (part.find('\r') != std::string::npos) throw refused(where, line.first, "a CR that ends no line");
        line.written += part + '\n';
        const bool joins = !part.empty() && part.back() == '\\';
        if (joins) part.pop_back();
        line.text += part;
        if (!joins) return true;
    }
    if (line.last < line.first) return false;
    // A backslash ending the last line joins none of the lines written after it.
    line.written += '\n';
    return true;
}

// A comment reads as a blank, one over several lines too: the line's code is its text with each blanked, and commentOpenedOn the line a `/* */` comment open at its end began on.
void readCode(Line& line, std::optional<uint32_t>& commentOpenedOn, const std::string& where) {
    std::string& code = line.code = line.text;
    bool hasCode = false;  // Whether the line holds code before the byte read.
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
    // In a group the compile skips, NVIDIA opens no comment after code on its line, where Mesa does; and the #line written, from the file's first include on, after a line whose code holds a '#' would fall inside one. A comment open at the line's end began after all its code.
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
    // Blanks may stand after the '#'.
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

// Reads a file's lines, or the prelude's, refusing what ShaderSources refuses, and hands each to take with the #include it is, if it is one.
template <typename Take>
void readText(std::istream& in, const std::string& where, const Take& take) {
    Line line;
    std::optional<uint32_t> commentOpenedOn;
    while (readLine(in, where, line)) {
        readCode(line, commentOpenedOn, where);
        const std::optional<Include> include = includeIn(line, where);
        // A driver reads a comment's mark inside quotes as text, where this reads a mark: GLSL has no strings.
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
    // An include of a file still being read inlines nothing, so a cycle ends: the driver reading this is inside that file, the stage or a copy whose guard is defined only at its end.
    if (std::find(reading.begin(), reading.end(), key) != reading.end()) return;
    // Its source number to #line and its guard: its place among the files the program read, from 1, as the prelude is 0.
    const auto known  = std::find(read.begin(), read.end(), key);
    const auto source = std::to_string(known - read.begin() + 1);
    if (known == read.end()) read.push_back(key);

    std::error_code ec;
    // Asked before it is opened: a folder opens under libstdc++ and reads as no lines, and a FIFO's opening waits for a writer.
    const bool regular = fs::is_regular_file(filePath, ec);
    // As bytes: read as text, Windows drops a CR before each LF and ends a file at a Ctrl-Z.
    std::ifstream in;
    if (regular) in.open(filePath, std::ios::binary);
    if (!in.is_open()) {
        const std::string file = "'" + filePath.string() + "'";
        if (includer.file.empty()) throw std::runtime_error("Shader stage " + file + " cannot be opened");
        throw std::runtime_error(
            "Shader include " + file + ", named in '" + includer.file.string() + "', cannot be opened"
        );
    }

    // Groups are not read here, so include-once is the driver's, by the groups it takes: the first copy it compiles to its end defines the guard.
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
            // The directive kept as a `//` comment; what stands before its '#', which may close a comment, kept before it.
            const size_t sign = include->sign;
            out << line.text.substr(0, sign) << "// " << line.text.substr(sign, include->end - sign) << "\n";
            const Includer here{filePath, source, line.first};
            resolveIncludes(includedFile(filePath, include->path), here, reading, read, out);
            included = true;
        } else {
            out << line.written;
        }
        // A group the compile skips counts its lines but reads no #line in it, and every line a driver may end one on holds a '#' in its code. Before the file's first include its lines are written one for one, so none needs a #line, which a skipped group would count too.
        if (included && line.code.find('#') != std::string::npos) {
            out << "#line " << line.last + 1 << " " << source << "\n";
        }
    };
    readText(in, where, write);
    reading.pop_back();
    if (includer.file.empty()) return;
    // The check after the copy, its #error numbered as the include's line: what it stops is ShaderSources'.
    out << "#define " << guard << "\n" << named << "#endif\n#ifndef " << guard << "\n" << named;
    out << "#error the conditional groups of the file included here do not balance\n#endif\n";
}

} // namespace

const ShaderSources& shaderSources() {
    return heldSources();
}

void setShaderSources(ShaderSources sources) {
    if (!VKM_GUARD(!anyShaderLive(), "shader sources set while a program lives")) return;
    // Written as a file's lines are.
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
        // A name alone: other text could join the next line to its own, add a line, or cut the stage at a NUL; and one of the guards' would skip an include and its check.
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
    // #version must be the first line, and #included files never carry one.
    out << "#version " << GLSL_VERSION << " core\n" << heldSources().prelude;
    for (const std::string& name : defines) out << "#define " << name << "\n";
    std::vector<std::string> reading;
    resolveIncludes(fs::path(filePath), Includer{}, reading, read, out);
    // Mesa keys its shader cache by the preprocessed text of a stage that holds "#include", in a comment too, which an #error leaves as it was: a file that gained one would build from the cache. Spaced after its '#', it is the same directive to every driver, and none to Mesa's cache check.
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
