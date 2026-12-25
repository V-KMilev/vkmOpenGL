// Shaders with no GL context: what the preprocessor writes and refuses, and a reload's look at the files.

#include <chrono>
#include <exception>
#include <filesystem>
#include <future>
#include <sstream>
#include <string>
#include <vector>

#include "vkm_log/assert.h"
#include "vkm_log/log_file.h"

#include "vkm_opengl/core/version.h"
#include "vkm_opengl/detail/shader_preprocess.h"
#include "vkm_opengl/shader/compute_shader.h"
#include "vkm_opengl/shader/shader.h"
#include "vkm_opengl/shader/shader_builds.h"
#include "vkm_opengl/shader/shader_sources.h"

#include "refused.h"
#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

using Vkm::OpenGLTest::REFUSED;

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

TEST("a stage is its #version, then the prelude, and then the source as written") {
    writeText(scratch() / "plain.glsl", "void main() {}\n");
    CHECK(sourceOf("plain.glsl") == versionLine() + "#line 1 1\nvoid main() {}\n");

    setPrelude("const int ANSWER = 42;\n");
    CHECK(sourceOf("plain.glsl") == versionLine() + "const int ANSWER = 42;\n#line 1 1\nvoid main() {}\n");

    setPrelude("");
    CHECK(!has(sourceOf("plain.glsl"), "ANSWER"));
}

TEST("a program's defines come after the prelude, in the order they were given") {
    writeText(scratch() / "plain.glsl", "void main() {}\n");
    setPrelude("const int N = 1;\n");
    const std::string path    = (scratch() / "plain.glsl").string();
    const std::string prelude = versionLine() + "const int N = 1;\n";
    const std::string defines = "#define SHADOWS\n#define _SKINNED_2\n";
    CHECK(stageOf(path, {"SHADOWS", "_SKINNED_2"}) == prelude + defines + "#line 1 1\nvoid main() {}\n");
    const std::string close =
        "#define VKM_INCLUDED\n#define VKM_INCLUDED2\n#define XVKM_INCLUDED_2\n#line 1 1\n";
    CHECK(has(stageOf(path, {"VKM_INCLUDED", "VKM_INCLUDED2", "XVKM_INCLUDED_2"}), close));
    CHECK(Vkm::Test::logText().empty());
}

TEST("an #include is replaced by the text of the file, found beside the file that names it") {
    writeText(scratch() / "helper.glsl", HELPER);
    const std::string uses = writtenOf("uses.glsl", "#include \"helper.glsl\"\nvoid main() {}\n");
    CHECK(uses == HELPED + guarded(2, HELPER) + "#line 2 1\nvoid main() {}\n");

    // Found from the folder of the file that names it, not from the working directory.
    writeText(scratch() / "sub" / "leaf.glsl", "int leaf;\n");
    writeText(scratch() / "sub" / "inner.glsl", "#include \"leaf.glsl\"\n");
    writeText(scratch() / "outer.glsl", "#include \"sub/inner.glsl\"\n");
    CHECK(has(sourceOf("outer.glsl"), "int leaf;"));

    writeText(scratch() / "commented.glsl", "// #include \"helper.glsl\"\nint only;\n");
    CHECK(!has(sourceOf("commented.glsl"), "float helper()"));
}

TEST("a file with CR LF line ends is read as one with LF line ends") {
    writeText(scratch() / "helper.glsl", "float helper() { return 1.0; }\r\n");
    const std::string crlf = "#include \"helper.glsl\"\r\nint \\\r\n    c;\r\nint d;\r\n";
    const std::string lf   = "#line 2 1\nint \\\n    c;\nint d;\n";
    CHECK(writtenOf("crlf.glsl", crlf) == HELPED + guarded(2, HELPER) + lf);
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

TEST("a folder in place of a shader file throws that it cannot be opened") {
    fs::create_directories(scratch() / "lighting");
    writeText(scratch() / "uses.glsl", "#include \"lighting\"\nvoid main() {}\n");
    const std::string folder   = "'" + (scratch() / "lighting").string() + "'";
    const std::string includer = "'" + (scratch() / "uses.glsl").string() + "'";
    const std::string stage    = thrown([] { sourceOf("lighting"); });
    const std::string included = thrown([] { sourceOf("uses.glsl"); });
    CHECK(stage == "Shader stage " + folder + " cannot be opened");
    CHECK(included == "Shader include " + folder + ", named in " + includer + ", cannot be opened");

    // An empty path names the including file's folder.
    writeText(scratch() / "empty.glsl", "#include \"\"\n");
    const std::string ownFolder = "'" + (scratch() / "").string() + "'";
    const std::string naming    = "'" + (scratch() / "empty.glsl").string() + "'";
    const std::string empty     = thrown([] { sourceOf("empty.glsl"); });
    CHECK(empty == "Shader include " + ownFolder + ", named in " + naming + ", cannot be opened");
}

TEST("a missing include throws with its own name and the file that includes it") {
    writeText(scratch() / "uses.glsl", "#include \"gone.glsl\"\nvoid main() {}\n");
    writeText(scratch() / "program" / "compute.shader", "#include \"gone.glsl\"\nvoid main() {}\n");
    const std::string stage    = thrown([] { sourceOf("nope.glsl"); });
    const std::string included = thrown([] { sourceOf("uses.glsl"); });
    const std::string program  = thrown([] { Vkm::OpenGL::ComputeShader((scratch() / "program").string()); });
    CHECK(has(stage, (scratch() / "nope.glsl").string()));
    CHECK(has(included, (scratch() / "gone.glsl").string()));
    CHECK(has(included, (scratch() / "uses.glsl").string()));
    CHECK(has(program, (scratch() / "program" / "gone.glsl").string()));
    CHECK(has(program, (scratch() / "program" / "compute.shader").string()));
    CHECK(Vkm::Test::logText().empty());
}

TEST("an #include without a quoted path throws with its file and line") {
    writeText(scratch() / "unquoted.glsl", "int before;\n#include helper.glsl\n");
    writeText(scratch() / "prefixed.glsl", "#include x \"helper.glsl\"\n");
    writeText(scratch() / "split.glsl", "int before;\n#include \\\nhelper.glsl\n");
    writeText(scratch() / "program" / "compute.shader", "#include \"half.glsl\"\nvoid main() {}\n");
    writeText(scratch() / "program" / "half.glsl", "#include \"helper.glsl\n");
    const std::string stage    = thrown([] { sourceOf("unquoted.glsl"); });
    const std::string program  = thrown([] { Vkm::OpenGL::ComputeShader((scratch() / "program").string()); });
    const std::string unquoted = ": an #include without a quoted path";
    CHECK(stage == "Shader file '" + (scratch() / "unquoted.glsl").string() + "', line 2" + unquoted);
    CHECK(has(thrown([] { sourceOf("prefixed.glsl"); }), "', line 1" + unquoted));
    CHECK(has(thrown([] { sourceOf("split.glsl"); }), "', line 2" + unquoted));
    CHECK(has(program, (scratch() / "program" / "half.glsl").string() + "', line 1" + unquoted));
    CHECK(Vkm::Test::logText().empty());
}

TEST("a byte order mark at the start of a file is dropped") {
    const std::string mark = "\xEF\xBB\xBF";
    writeText(scratch() / "helper.glsl", mark + HELPER);
    const std::string read = writtenOf("marked.glsl", mark + "#include \"helper.glsl\"\n");
    CHECK(read == HELPED + guarded(2, HELPER) + "#line 2 1\n");
}

TEST("the log line of a reload has the library's name and the SHADER category") {
    writeText(scratch() / "shaders" / "old.glsl", "int x;\n");

    // The first look is only noted. No shader is live to rebuild.
    setShaderSources({scratch() / "shaders", {}, {}});
    CHECK(reloadChangedShaders(lookAtShaderFiles()) == 0u);
    writeText(scratch() / "shaders" / "new.glsl", "int x;\n");
    const fs::file_time_type later = fs::file_time_type::clock::now() + std::chrono::hours(1);
    fs::last_write_time(scratch() / "shaders" / "new.glsl", later);
    CHECK(reloadChangedShaders(lookAtShaderFiles()) == 0u);

    std::istringstream log(Vkm::Test::logText());
    int lines   = 0;
    bool reload = false;
    for (std::string text; std::getline(log, text);) {
        const auto line = Vkm::Log::parseLine(text);
        REQUIRE(line.has_value());
        ++lines;
        CHECK(line->suffix == "VKM-OPENGL");
        CHECK(line->category == "SHADER");
        if (line->message.find("Reloaded 0 shader") != std::string_view::npos) reload = true;
    }
    CHECK(lines == 1);
    CHECK(reload);
}

TEST("a program folder without one of its stages throws with the missing file's name") {
    writeText(scratch() / "half" / "vertex.shader", "void main() {}\n");
    const std::string graphics = thrown([] { Vkm::OpenGL::Shader((scratch() / "half").string()); });
    const std::string compute  = thrown([] { Vkm::OpenGL::ComputeShader((scratch() / "half").string()); });
    CHECK(has(graphics, (scratch() / "half" / "fragment.shader").string()));
    CHECK(has(compute, (scratch() / "half" / "compute.shader").string()));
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
    CHECK(Vkm::Test::countInLog("Reloaded 0 shader") == 1);
}

TEST("an include is looked for beside its file first, and then in the include folder") {
    writeText(scratch() / "shaders" / "include" / "camera.glsl", "int shared;\n");
    const std::string includes = "#include \"camera.glsl\"\n#include \"local.glsl\"\n";
    writeText(scratch() / "shaders" / "sky" / "compute.shader", includes);
    writeText(scratch() / "shaders" / "sky" / "local.glsl", "int local;\n");
    setShaderSources({scratch() / "shaders", "include", {}});
    const std::string sky = stageOf(scratch() / "shaders" / "sky" / "compute.shader");
    CHECK(has(sky, "int shared;\n"));
    CHECK(has(sky, "int local;\n"));

    writeText(scratch() / "shaders" / "sky" / "camera.glsl", "int own;\n");
    const std::string own = stageOf(scratch() / "shaders" / "sky" / "compute.shader");
    CHECK(has(own, "int own;\n"));
    CHECK(!has(own, "int shared;"));
}
