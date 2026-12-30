// Shaders with no GL context: what the preprocessor writes and refuses, and a reload's look at the files.

#include <chrono>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <functional>
#include <future>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "vkm_log/log_file.h"

#include "vkm_opengl/core/version.h"
#include "vkm_opengl/detail/shader_preprocess.h"
#include "vkm_opengl/shader/compute_shader.h"
#include "vkm_opengl/shader/shader.h"
#include "vkm_opengl/shader/shader_builds.h"
#include "vkm_opengl/shader/shader_sources.h"

#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

namespace {

namespace fs = std::filesystem;

using Vkm::OpenGL::lookAtShaderFiles;
using Vkm::OpenGL::preprocessShaderSource;
using Vkm::OpenGL::reloadChangedShaders;
using Vkm::OpenGL::setShaderSources;
using Vkm::Test::scratch;
using Vkm::Test::writeText;

std::string stageOf(const fs::path& path, const std::vector<std::string>& defines = {}) {
    std::vector<std::string> read;
    return preprocessShaderSource(path.string(), defines, read);
}

std::string sourceOf(const std::string& name) { return stageOf(scratch() / name); }

bool has(const std::string& text, const std::string& what) { return text.find(what) != std::string::npos; }

std::string versionLine() { return "#version " + std::to_string(Vkm::OpenGL::GLSL_VERSION) + " core\n"; }

void setPrelude(const std::string& prelude) { setShaderSources({{}, {}, prelude}); }

template <typename Make>
std::string thrown(const Make& make) {
    try {
        make();
    } catch (const std::exception& error) {
        return error.what();
    }
    return {};
}

std::string writtenOf(const std::string& name, const std::string& text) {
    writeText(scratch() / name, text);
    const std::string stage = sourceOf(name);
    const std::string first = "#line 1 1\n";
    return stage.substr(stage.find(first) + first.size());
}

std::string guarded(int n, const std::string& text, int at = 1) {
    const std::string guard = "VKM_INCLUDED_" + std::to_string(n);
    const std::string named = "#line " + std::to_string(at) + " 1\n";
    const std::string first = "#line 1 " + std::to_string(n) + "\n";
    const std::string opens = "#ifndef " + guard + "\n";
    const std::string ends  = "#define " + guard + "\n" + named + "#endif\n";
    const std::string error = "#error the conditional groups of the file included here do not balance\n";
    return named + opens + first + text + ends + opens + named + error + "#endif\n";
}

std::string directive(const std::string& name) { return "// # include \"" + name + "\"\n"; }

constexpr const char* HELPER = "float helper() { return 1.0; }\n";
const std::string     HELPED = directive("helper.glsl");

} // namespace

TEST("a stage is its #version, the prelude, the program's defines and then the source as written") {
    writeText(scratch() / "plain.glsl", "void main() {}\n");
    const fs::path path = scratch() / "plain.glsl";
    const std::string source = "#line 1 1\nvoid main() {}\n";
    CHECK(stageOf(path) == versionLine() + source);

    setPrelude("const int N = 1;\n");
    const std::string opened  = versionLine() + "const int N = 1;\n";
    const std::string defines = "#define SHADOWS\n#define _SKINNED_2\n";
    CHECK(stageOf(path) == opened + source);
    CHECK(stageOf(path, {"SHADOWS", "_SKINNED_2"}) == opened + defines + source);
    // Close to the names that guard the includes, and yet none of them.
    const std::string close = "#define VKM_INCLUDED\n#define VKM_INCLUDED2\n#define XVKM_INCLUDED_2\n";
    CHECK(stageOf(path, {"VKM_INCLUDED", "VKM_INCLUDED2", "XVKM_INCLUDED_2"}) == opened + close + source);

    setPrelude("");
    CHECK(stageOf(path) == versionLine() + source);
    CHECK(Vkm::Test::logText().empty());
}

TEST("an #include is replaced by the file's text, from beside the file that names it or the include folder") {
    const std::string mark = "\xEF\xBB\xBF";
    struct Row {
        const char* what;
        std::string helper;
        std::string source;
        std::string after;
    };
    const Row rows[] = {
        {"as written", HELPER, "#include \"helper.glsl\"\nvoid main() {}\n", "void main() {}\n"},
        {"CR LF line ends", "float helper() { return 1.0; }\r\n", "#include \"helper.glsl\"\r\nint \\\r\n    c;\r\n", "int \\\n    c;\n"},
        {"byte order marks", mark + HELPER, mark + "#include \"helper.glsl\"\n", ""},
    };
    for (const Row& row : rows) {
        std::printf("  %s\n", row.what);
        writeText(scratch() / "helper.glsl", row.helper);
        CHECK(writtenOf("uses.glsl", row.source) == HELPED + guarded(2, HELPER) + "#line 2 1\n" + row.after);
    }
    writeText(scratch() / "commented.glsl", "// #include \"helper.glsl\"\nint only;\n");
    CHECK(!has(sourceOf("commented.glsl"), "float helper()"));

    setShaderSources({scratch(), "include", {}});
    writeText(scratch() / "include" / "leaf.glsl", "int shared;\n");
    writeText(scratch() / "sub" / "inner.glsl", "#include \"leaf.glsl\"\n");
    writeText(scratch() / "outer.glsl", "#include \"sub/inner.glsl\"\n");
    CHECK(has(sourceOf("outer.glsl"), "int shared;"));
    writeText(scratch() / "sub" / "leaf.glsl", "int own;\n");
    CHECK(has(sourceOf("outer.glsl"), "int own;"));
    CHECK(!has(sourceOf("outer.glsl"), "int shared;"));
}

TEST("after a file's first include, each line with a '#' in its code is followed by a #line") {
    writeText(scratch() / "helper.glsl", HELPER);
    const std::string group   = "#ifdef A\n#include \"helper.glsl\"\n#endif\nint b;\n";
    const std::string inlined = HELPED + guarded(2, HELPER, 2) + "#line 3 1\n";
    const std::string ended   = "#endif\n#line 4 1\nint b;\n";
    CHECK(writtenOf("group.glsl", group) == "#ifdef A\n" + inlined + ended);

    // Lines that some driver may read as a directive.
    const std::string first   = "#include \"helper.glsl\"\n";
    const std::string after   = HELPED + guarded(2, HELPER) + "#line 2 1\n";
    const std::string comment = "/* a\n */ #endif\n";
    CHECK(writtenOf("comment.glsl", first + comment + "int b;\n") == after + comment + "#line 4 1\nint b;\n");
    const std::string anywhere = "x #ifdef Y\n#line 3 1\n#ifdefA\n#line 4 1\n#\n#line 5 1\n";
    CHECK(writtenOf("anywhere.glsl", first + "x #ifdef Y\n#ifdefA\n#\n") == after + anywhere);
    const std::string joined = "#define F(a) \\\n    a\n";
    CHECK(writtenOf("joined.glsl", first + joined + "int c;\n") == after + joined + "#line 4 1\nint c;\n");
    const std::string hidden = "// #endif\n/* #endif */\n/*\n#endif\n*/\nint b; // #endif\n";
    CHECK(writtenOf("hidden.glsl", first + hidden) == after + hidden);
    // A backslash at the end of a file's last line joins nothing to it.
    CHECK(writtenOf("last.glsl", first + "#define E \\\n") == after + "#define E \\\n\n#line 3 1\n");

    // Before the first include, the lines are written one for one.
    const std::string before  = "#if 0\nint b;\n#elif 1\n#else\n#endif\n";
    const std::string written = before + HELPED + guarded(2, HELPER, 6) + "#line 7 1\n";
    CHECK(writtenOf("before.glsl", before + first) == written);
}

TEST("a file is copied in each time it is included, and a cycle of includes ends") {
    writeText(scratch() / "helper.glsl", HELPER);
    const std::string twice = writtenOf("twice.glsl", "#include \"helper.glsl\"\n#include \"helper.glsl\"\n");
    const std::string again = HELPED + guarded(2, HELPER, 2) + "#line 3 1\n";
    CHECK(twice == HELPED + guarded(2, HELPER) + "#line 2 1\n" + again);

    const std::string cycle = writtenOf("cycle.glsl", "#include \"cycle.glsl\"\nint after;\n");
    CHECK(cycle == directive("cycle.glsl") + "#line 2 1\nint after;\n");
    writeText(scratch() / "b.glsl", "#include \"a.glsl\"\nint b;\n");
    const std::string pair = writtenOf("a.glsl", "#include \"b.glsl\"\nint a;\n");
    const std::string b    = directive("a.glsl") + "#line 2 2\nint b;\n";
    CHECK(pair == directive("b.glsl") + guarded(2, b) + "#line 2 1\nint a;\n");
}

TEST("a shader file that cannot be read throws, and the message names it and the file that includes it") {
    fs::create_directories(scratch() / "folder");
    const std::pair<const char*, const char*> files[] = {
        {"missing.glsl", "#include \"gone.glsl\"\n"},
        {"lighting.glsl", "#include \"folder\"\n"},
        {"empty.glsl", "#include \"\"\n"},
        {"unquoted.glsl", "int before;\n#include helper.glsl\n"},
        {"prefixed.glsl", "#include x \"helper.glsl\"\n"},
        {"split.glsl", "int before;\n#include \\\nhelper.glsl\n"},
        {"program/compute.shader", "#include \"half.glsl\"\nvoid main() {}\n"},
        {"program/half.glsl", "#include \"helper.glsl\n"},
        {"stageless/vertex.shader", "void main() {}\n"},
    };
    for (const auto& [name, text] : files) writeText(scratch() / name, text);

    const auto stage    = [](const char* name) { return [=] { sourceOf(name); }; };
    const auto graphics = [](const char* name) { return [=] { Vkm::OpenGL::Shader((scratch() / name).string()); }; };
    const auto compute  = [](const char* name) { return [=] { Vkm::OpenGL::ComputeShader((scratch() / name).string()); }; };
    const auto at       = [](const char* name) { return "'" + (scratch() / name).make_preferred().string() + "'"; };
    const std::string closed   = " cannot be opened";
    const std::string unquoted = ": an #include without a quoted path";
    struct Row {
        std::function<void()> make;
        std::string           said;
    };
    const Row rows[] = {
        {stage("nope.glsl"), "Shader stage " + at("nope.glsl") + closed},
        {stage("folder"), "Shader stage " + at("folder") + closed},
        {graphics("stageless"), "Shader stage " + at("stageless/fragment.shader") + closed},
        {compute("stageless"), "Shader stage " + at("stageless/compute.shader") + closed},
        {stage("missing.glsl"), "Shader include " + at("gone.glsl") + ", named in " + at("missing.glsl") + "," + closed},
        {stage("lighting.glsl"), "Shader include " + at("folder") + ", named in " + at("lighting.glsl") + "," + closed},
        // An empty path names the folder of the file.
        {stage("empty.glsl"), "Shader include " + at("") + ", named in " + at("empty.glsl") + "," + closed},
        {stage("unquoted.glsl"), "Shader file " + at("unquoted.glsl") + ", line 2" + unquoted},
        {stage("prefixed.glsl"), "Shader file " + at("prefixed.glsl") + ", line 1" + unquoted},
        {stage("split.glsl"), "Shader file " + at("split.glsl") + ", line 2" + unquoted},
        {compute("program"), "Shader file " + at("program/half.glsl") + ", line 1" + unquoted},
    };
    for (const Row& row : rows) CHECK(thrown(row.make) == row.said);
    CHECK(Vkm::Test::logText().empty());
}

TEST("a look made on another thread is compared when it is handed over, and a file written since is left to the next look") {
    const fs::path file = scratch() / "shaders" / "a.glsl";
    writeText(file, "int a;\n");
    setShaderSources({file.parent_path(), {}, {}});
    const auto lookElsewhere = [] { return std::async(std::launch::async, lookAtShaderFiles).get(); };
    CHECK(reloadChangedShaders(lookElsewhere()) == 0u);

    const Vkm::OpenGL::ShaderFiles seen = lookElsewhere();
    fs::last_write_time(file, fs::file_time_type::clock::now() + std::chrono::hours(1));
    CHECK(reloadChangedShaders(seen) == 0u);
    CHECK(Vkm::Test::logText().empty());
    CHECK(reloadChangedShaders(lookElsewhere()) == 0u);

    std::istringstream log(Vkm::Test::logText());
    std::string text;
    REQUIRE(std::getline(log, text));
    const auto line = Vkm::Log::parseLine(text);
    REQUIRE(line);
    CHECK(line->suffix == "VKM-OPENGL");
    CHECK(line->category == "SHADER");
    CHECK(line->message.find("Reloaded 0 shader") != std::string_view::npos);
    CHECK(!std::getline(log, text));
}
