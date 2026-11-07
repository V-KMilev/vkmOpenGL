// Shaders with no GL context: the preprocessor (the prelude, a variant's defines, includes beside a file and in the include folder), a program that refuses its files before any GL call, the reload's line and its walk.

#include <chrono>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

#ifndef _WIN32
    #include <sys/stat.h>
#endif

#include "vkm_log/assert.h"
#include "vkm_log/log_file.h"

#include "vkm_opengl/core/version.h"
#include "vkm_opengl/detail/shader_preprocess.h"
#include "vkm_opengl/shader/compute_shader.h"
#include "vkm_opengl/shader/shader.h"
#include "vkm_opengl/shader/shader_reload.h"
#include "vkm_opengl/shader/shader_sources.h"

#include "refused.h"
#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

using Vkm::OpenGLTest::REFUSED;

namespace {

namespace fs = std::filesystem;

using Vkm::OpenGL::preprocessShaderSource;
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

std::string thrownReading(const std::string& name, const std::string& text) {
    writeText(scratch() / name, text);
    return thrown([&name] { sourceOf(name); });
}

// What the stage of the file written with text writes past its first #line.
std::string writtenOf(const std::string& name, const std::string& text) {
    writeText(scratch() / name, text);
    const std::string stage = sourceOf(name);
    const std::string first = "#line 1 1\n";
    return stage.substr(stage.find(first) + first.size());
}

// What an include on the stage's line at of the file of source number n writes: its text in its guard, its lines numbered from 1, the guard defined at its end, then the check that a copy of the file ended; the guard's #ifndef and #endif and the check's #error numbered as the include's line.
std::string guarded(int n, const std::string& text, int at = 1) {
    const std::string guard = "VKM_INCLUDED_" + std::to_string(n);
    const std::string named = "#line " + std::to_string(at) + " 1\n";
    const std::string first = "#line 1 " + std::to_string(n) + "\n";
    const std::string opens = "#ifndef " + guard + "\n";
    const std::string ends  = "#define " + guard + "\n" + named + "#endif\n";
    const std::string error = "#error the conditional groups of the file included here do not balance\n";
    return named + opens + first + text + ends + opens + named + error + "#endif\n";
}

// What an include of name's directive is written as: a comment, its '#' apart from its name.
std::string directive(const std::string& name) { return "// # include \"" + name + "\"\n"; }

constexpr const char* HELPER = "float helper() { return 1.0; }\n";
const std::string     HELPED = directive("helper.glsl");

} // namespace

TEST("the prelude's #version is GLSL_VERSION, the GLSL of the OpenGL the library needs") {
    CHECK(Vkm::OpenGL::GLSL_VERSION == Vkm::OpenGL::OPENGL_MAJOR * 100 + Vkm::OpenGL::OPENGL_MINOR * 10);
    writeText(scratch() / "plain.glsl", "void main() {}\n");
    CHECK(sourceOf("plain.glsl").rfind(versionLine(), 0) == 0u);
}

TEST("a stage is its #version, then the prelude's constants, then a #line 1 1 and the source as written") {
    writeText(scratch() / "plain.glsl", "void main() {}\n");
    CHECK(sourceOf("plain.glsl") == versionLine() + "#line 1 1\nvoid main() {}\n");

    setPrelude("const int ANSWER = 42;\n");
    CHECK(sourceOf("plain.glsl") == versionLine() + "const int ANSWER = 42;\n#line 1 1\nvoid main() {}\n");

    setPrelude("");
    CHECK(!has(sourceOf("plain.glsl"), "ANSWER"));
}

TEST("a variant's defines are declared after the prelude, in order, before the source, names close to VKM_INCLUDED_ as any other") {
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

TEST("a define that is not a GLSL name, or begins VKM_INCLUDED_, stops the program with the library's asserts on, saying which and where, and with them off it is logged and no program is made, which no later call uses") {
    writeText(scratch() / "program" / "vertex.shader", "void main() {}\n");
    writeText(scratch() / "program" / "fragment.shader", "void main() {}\n");
    setShaderSources({scratch(), {}, {}});
    const std::string nul("A\0B", 3);
    const std::vector<std::string> notNames = {
        "", nul, "2D", "A B", "A\\", "A\nB", "A\r", "\xEF\xBB\xBF" "A", "A\xC3\xA9", "VKM_INCLUDED_2"
    };
    // Refused before any GL call, and with them off nothing after reaches GL either: no context is needed.
    for (const std::string& define : notNames) {
        const auto make = [&define] {
            Vkm::OpenGL::Shader shader("program", {"FINE", define, "LAST"});
            CHECK(shader.id() == 0u);
            shader.bind();
            shader.setUniform1f("f", 1.0f);
            CHECK(!shader.hasUniform("f"));
        };
        CHECK(Vkm::Test::inChild(make) == REFUSED);
    }
    // With the asserts on, each child stops at its refusal, before any call.
    const int calls = Vkm::Log::ASSERTS ? 0 : 10;
    CHECK(Vkm::Test::countInLog("bind on a program holding no name") == calls);
    CHECK(Vkm::Test::countInLog("uniformLocation on a program holding no name") == 2 * calls);
    CHECK(Vkm::Test::countInLog("is not a GLSL name") == 10);
    CHECK(Vkm::Test::countInLog("shader 'program': define 1, 'A B', is not a GLSL name") == 1);
    CHECK(Vkm::Test::countInLog("define 1, 'A', is not a GLSL name") == 1);
    CHECK(Vkm::Test::countInLog("define 1, 'VKM_INCLUDED_2', is not a GLSL name") == 1);
}

TEST("a prelude is written as a file's lines are: its byte order mark dropped, each line ended by an LF, and a last one a backslash ends given another, before the defines") {
    writeText(scratch() / "plain.glsl", "void main() {}\n");
    const std::string path = (scratch() / "plain.glsl").string();
    const auto written = [&path](const std::string& prelude) {
        setPrelude(prelude);
        const std::string stage = stageOf(path, {"SHADOWS"});
        const std::string after = "#define SHADOWS\n#line 1 1\nvoid main() {}\n";
        CHECK(stage.rfind(versionLine(), 0) == 0u);
        CHECK(stage.size() >= versionLine().size() + after.size());
        CHECK(stage.compare(stage.size() - after.size(), after.size(), after) == 0);
        return stage.substr(versionLine().size(), stage.size() - versionLine().size() - after.size());
    };
    CHECK(written("const int N = 1;") == "const int N = 1;\n");
    CHECK(written("\xEF\xBB\xBF" "const int N = 1;\n") == "const int N = 1;\n");
    CHECK(written("const int N = 1;\r\nconst int M = 2;\r\n") == "const int N = 1;\nconst int M = 2;\n");
    CHECK(written("const int N = 1; \\") == "const int N = 1; \\\n\n");
    CHECK(written("const int N = 1; \\\r\n") == "const int N = 1; \\\n\n");
    CHECK(written("") == "");
}

TEST("a prelude that holds an #include, or what ShaderSources refuses in a file, stops the program with the library's asserts on, saying what and on which line, and with them off it is logged and the prelude set before kept") {
    writeText(scratch() / "plain.glsl", "void main() {}\n");
    const auto refuses = [](const std::string& prelude, const std::string& why) {
        const Vkm::Test::Ended ended = Vkm::Test::inChild([&prelude] {
            setPrelude("const int N = 1;\n");
            setPrelude(prelude);
            CHECK(sourceOf("plain.glsl") == versionLine() + "const int N = 1;\n#line 1 1\nvoid main() {}\n");
        });
        return ended == REFUSED && Vkm::Test::countInLog("The prelude, " + why) == 1;
    };
    CHECK(refuses("int a;\nint b; /* c\n", "line 2: a /* */ comment begun after code"));
    CHECK(refuses("int a;\nint b;\n/* c\nint d;\n", "line 3: a /* */ comment never closed"));
    CHECK(refuses("#include \"c.glsl\"\n", "line 1: an #include"));
    CHECK(refuses("int a;\n#include c.glsl\n", "line 2: an #include without a quoted path"));
    CHECK(refuses("int a;\nint b;\n#include \"c.glsl\" int d;\n", "line 3: an #include followed by code"));
    CHECK(refuses("#pragma \"a\"\n", "line 1: a quote outside a comment"));
    CHECK(refuses("int a;\n#define S 'a'\n", "line 2: a quote outside a comment"));
    CHECK(refuses("int a;\nint b;\nint c;\nint d\xC3\xA9;\n", "line 4: a byte past ASCII outside a comment"));
    CHECK(refuses(std::string("int a;\nint b;\nint c;\nint d;\nint e;") + '\0' + "\n", "line 5: a NUL byte"));
    CHECK(refuses("int a;\rint b;\n", "line 1: a CR that ends no line"));
    const std::string fine = "int a; /* c */\n// #include \"c.glsl\" \xC3\xA9\n";
    CHECK(Vkm::Test::inChild([&fine] { setPrelude(fine); }) == Vkm::Test::Ended::Returned);
}

TEST("an include is inlined where it stands, in its guard, relative to its own file, the directive kept as a comment, each file's lines after a #line of their own number") {
    writeText(scratch() / "helper.glsl", HELPER);
    const std::string uses = writtenOf("uses.glsl", "#include \"helper.glsl\"\nvoid main() {}\n");
    CHECK(uses == HELPED + guarded(2, HELPER) + "#line 2 1\nvoid main() {}\n");

    // Nested, each resolved from the folder of the file that names it, never the process's.
    writeText(scratch() / "sub" / "leaf.glsl", "int leaf;\n");
    writeText(scratch() / "sub" / "inner.glsl", "#include \"leaf.glsl\"\n");
    writeText(scratch() / "outer.glsl", "#include \"sub/inner.glsl\"\n");
    CHECK(has(sourceOf("outer.glsl"), "int leaf;"));

    // A directive in a comment is not one.
    writeText(scratch() / "commented.glsl", "// #include \"helper.glsl\"\nint only;\n");
    CHECK(!has(sourceOf("commented.glsl"), "float helper()"));
}

TEST("a file of CR LF lines is written in LF lines, one for one") {
    writeText(scratch() / "helper.glsl", "float helper() { return 1.0; }\r\n");
    const std::string crlf = "#include \"helper.glsl\"\r\nint \\\r\n    c;\r\nint d;\r\n";
    const std::string lf   = "#line 2 1\nint \\\n    c;\nint d;\n";
    CHECK(writtenOf("crlf.glsl", crlf) == HELPED + guarded(2, HELPER) + lf);
}

TEST("an include is read with blanks around its '#' and each comment a blank, a backslash joining lines first, and none in a comment") {
    writeText(scratch() / "helper.glsl", HELPER);
    const std::string inlined = guarded(2, HELPER) + "#line 2 1\n";
    const std::string spaced  = "#  include \"helper.glsl\"";
    CHECK(writtenOf("spaced.glsl", "  " + spaced + "\n") == "  // " + spaced + "\n" + inlined);
    const std::string inside = "# /* c */ include /* \"old.glsl\" */ \"helper.glsl\"";
    CHECK(writtenOf("inside.glsl", inside + "\n") == "// " + inside + "\n" + inlined);
    const std::string split = writtenOf("split.glsl", "#incl\\\nude \"helper.glsl\"\n");
    CHECK(split == HELPED + guarded(2, HELPER) + "#line 3 1\n");

    // What stands before an include's '#' stays outside its comment, where it may close one, and a quote in it names no file.
    const std::string closes = writtenOf("closes.glsl", "/* a\n*/ #include \"helper.glsl\"\n");
    CHECK(closes == "/* a\n*/ " + HELPED + guarded(2, HELPER, 2) + "#line 3 1\n");
    CHECK(has(writtenOf("quoted.glsl", "/* \"old.glsl\" */ #include \"helper.glsl\"\n"), "float helper()"));
    const std::string after = "/* c */ \\\n#include \"helper.glsl\"\nint d;\n";
    CHECK(writtenOf("after.glsl", after) == "/* c */ " + HELPED + guarded(2, HELPER) + "#line 3 1\nint d;\n");

    // A `/*` in a `//` comment opens none, a backslash carrying the comment on or not; one a backslash splits does.
    CHECK(has(writtenOf("hidden.glsl", "int b; // no /* one\n#include \"helper.glsl\"\n"), "float helper()"));
    CHECK(has(writtenOf("carried.glsl", "// a \\\n/* b\n#include \"helper.glsl\"\n"), "float helper()"));
    const std::string opened = "/\\\n*\n#include \"missing.glsl\"\n*/\n";
    CHECK(writtenOf("opened.glsl", opened) == "/\\\n*\n# include \"missing.glsl\"\n*/\n");
    const std::string commented = "/*\n#include \"missing.glsl\"\n*/\n";
    CHECK(writtenOf("commented.glsl", commented) == "/*\n# include \"missing.glsl\"\n*/\n");

    // A directive's name is its letters, digits and '_', all of them.
    const std::string longer = "#include2 helper.glsl\n#includeA helper.glsl\n";
    CHECK(writtenOf("longer.glsl", longer) == "# include2 helper.glsl\n# includeA helper.glsl\n");
}

TEST("a stage holds no #include: each in its text, a comment's or the prelude's, is written # include") {
    setPrelude("// #include \"prelude.glsl\"\n");
    writeText(scratch() / "helper.glsl", "// #include \"old.glsl\"\n" + std::string(HELPER));
    const std::string comments = "/* #include \"a.glsl\" */ // #include \"b.glsl\"\n// #include#include\n";
    writeText(scratch() / "comments.glsl", comments + "#include \"helper.glsl\"\n");
    const std::string stage = sourceOf("comments.glsl");
    setPrelude("");
    CHECK(!has(stage, "#include"));
    CHECK(has(stage, "// # include \"prelude.glsl\"\n"));
    CHECK(has(stage, "/* # include \"a.glsl\" */ // # include \"b.glsl\"\n// # include# include\n" + HELPED));
    CHECK(has(stage, "// # include \"old.glsl\"\n" + std::string(HELPER)));
}

TEST("from a file's first include on, each line whose code holds a '#' is followed by a #line of the next") {
    writeText(scratch() / "helper.glsl", HELPER);
    const std::string group   = "#ifdef A\n#include \"helper.glsl\"\n#endif\nint b;\n";
    const std::string inlined = HELPED + guarded(2, HELPER, 2) + "#line 3 1\n";
    const std::string ended   = "#endif\n#line 4 1\nint b;\n";
    CHECK(writtenOf("group.glsl", group) == "#ifdef A\n" + inlined + ended);

    // Wherever a driver may read a directive: past a comment, mid-line, with a name the drivers read apart, a lone '#'.
    const std::string first   = "#include \"helper.glsl\"\n";
    const std::string after   = HELPED + guarded(2, HELPER) + "#line 2 1\n";
    const std::string comment = "/* a\n */ #endif\n";
    CHECK(writtenOf("comment.glsl", first + comment + "int b;\n") == after + comment + "#line 4 1\nint b;\n");
    const std::string anywhere = "x #ifdef Y\n#line 3 1\n#ifdefA\n#line 4 1\n#\n#line 5 1\n";
    CHECK(writtenOf("anywhere.glsl", first + "x #ifdef Y\n#ifdefA\n#\n") == after + anywhere);
    const std::string joined = "#define F(a) \\\n    a\n";
    CHECK(writtenOf("joined.glsl", first + joined + "int c;\n") == after + joined + "#line 4 1\nint c;\n");
    // A '#' in a comment is none.
    const std::string hidden = "// #endif\n/* #endif */\n/*\n#endif\n*/\nint b; // #endif\n";
    CHECK(writtenOf("hidden.glsl", first + hidden) == after + hidden);
    // A backslash ending a file's last line joins none of the lines written after it.
    CHECK(writtenOf("last.glsl", first + "#define E \\\n") == after + "#define E \\\n\n#line 3 1\n");

    // Before it, the file's lines are written one for one, a '#' in them or not.
    const std::string before  = "#if 0\nint b;\n#elif 1\n#else\n#endif\n";
    const std::string written = before + HELPED + guarded(2, HELPER, 6) + "#line 7 1\n";
    CHECK(writtenOf("before.glsl", before + first) == written);
}

TEST("no line written goes on from one a backslash ends: an include's last line, or its directive's") {
    writeText(scratch() / "ends.glsl", "float ends; \\\n");
    const std::string last = writtenOf("last.glsl", "#include \"ends.glsl\"\nint after;\n");
    const std::string ends = guarded(2, "float ends; \\\n\n");
    CHECK(last == directive("ends.glsl") + ends + "#line 2 1\nint after;\n");

    // The directive's lines are one, as GLSL joins them, and are written as a comment without what follows the path.
    writeText(scratch() / "helper.glsl", HELPER);
    const std::string inlined = HELPED + guarded(2, HELPER) + "#line 3 1\nint after;\n";
    CHECK(writtenOf("directive.glsl", "#include \"helper.glsl\" \\\n\nint after;\n") == inlined);
    CHECK(writtenOf("comment.glsl", "#include \"helper.glsl\" // a \\\n\nint after;\n") == inlined);
}

TEST("an include is inlined each time it stands, in its guard, and one of a file still being read inlines nothing, so a cycle ends") {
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

TEST("an include in a conditional group is read and inlined there, in its guard") {
    writeText(scratch() / "helper.glsl", HELPER);
    const std::string kept    = "#if A\n#elif B\n#else\n";
    const std::string grouped = kept + "#include \"helper.glsl\"\n#endif\n";
    const std::string ended   = "#line 5 1\n#endif\n#line 6 1\n";
    CHECK(writtenOf("grouped.glsl", grouped) == kept + HELPED + guarded(2, HELPER, 4) + ended);
    // A group the compile would skip is not read: the file must be there.
    const std::string gone = thrownReading("gone.glsl", "#if 0\n#include \"none.glsl\"\n#endif\n");
    CHECK(has(gone, (scratch() / "none.glsl").string() + "', named in"));
    // An include that leaves a group open is written as any other: its guard's #endif closes that group.
    writeText(scratch() / "open.glsl", "#ifdef A\n");
    const std::string open  = writtenOf("opens.glsl", "#include \"open.glsl\"\n#endif\n");
    const std::string opens = guarded(2, "#ifdef A\n");
    CHECK(open == directive("open.glsl") + opens + "#line 2 1\n#endif\n#line 3 1\n");
}

TEST("a chain of includes MOST_NESTED_INCLUDES files deep below its stage is read, and an include one deeper throws, naming its file and its line, before any GL call") {
    // Each file includes the next: the stage, then below it files 1 to below.
    const auto chainOf = [](const std::string& name, uint32_t below) {
        const fs::path folder = scratch() / name;
        for (uint32_t at = 0; at <= below; ++at) {
            const std::string next = at < below ? "#include \"" + std::to_string(at + 1) + ".glsl\"\n" : "";
            writeText(folder / (std::to_string(at) + ".glsl"), next + "float f" + std::to_string(at) + ";\n");
        }
        return thrown([&folder] { stageOf(folder / "0.glsl"); });
    };
    const uint32_t most = Vkm::OpenGL::MOST_NESTED_INCLUDES;
    CHECK(chainOf("deepest", most).empty());
    const std::string past = std::to_string(most);
    CHECK(has(chainOf("deeper", most + 1), past + ".glsl', line 1: an #include nested past " + past + " files below the stage"));
}

TEST("a folder named as a stage or an include throws as a file that will not open") {
    fs::create_directories(scratch() / "lighting");
    writeText(scratch() / "uses.glsl", "#include \"lighting\"\nvoid main() {}\n");
    const std::string folder   = "'" + (scratch() / "lighting").string() + "'";
    const std::string includer = "'" + (scratch() / "uses.glsl").string() + "'";
    const std::string stage    = thrown([] { sourceOf("lighting"); });
    const std::string included = thrown([] { sourceOf("uses.glsl"); });
    CHECK(stage == "Shader stage " + folder + " cannot be opened");
    CHECK(included == "Shader include " + folder + ", named in " + includer + ", cannot be opened");

    // An empty path names the including file's own folder.
    writeText(scratch() / "empty.glsl", "#include \"\"\n");
    const std::string ownFolder = "'" + (scratch() / "").string() + "'";
    const std::string naming    = "'" + (scratch() / "empty.glsl").string() + "'";
    const std::string empty     = thrown([] { sourceOf("empty.glsl"); });
    CHECK(empty == "Shader include " + ownFolder + ", named in " + naming + ", cannot be opened");
}

TEST("a FIFO named as an include throws as a file that will not open, and waits for no writer") {
#ifdef _WIN32
    Vkm::Test::skip("Windows has no FIFO in its file system");
#else
    REQUIRE(mkfifo((scratch() / "pipe.glsl").c_str(), 0600) == 0);
    writeText(scratch() / "uses.glsl", "#include \"pipe.glsl\"\n");
    const std::string pipe     = "'" + (scratch() / "pipe.glsl").string() + "'";
    const std::string includer = "'" + (scratch() / "uses.glsl").string() + "'";
    // In a child, whose time runs out, so an opening that waits fails the test in place of holding the suite.
    const Vkm::Test::Ended ended = Vkm::Test::inChild([&pipe, &includer] {
        const std::string included = thrown([] { sourceOf("uses.glsl"); });
        CHECK(included == "Shader include " + pipe + ", named in " + includer + ", cannot be opened");
    });
    CHECK(ended == Vkm::Test::Ended::Returned);
#endif
}

TEST("a stage or include that will not open throws once, naming it and its includer, before any GL call") {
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

TEST("a malformed #include throws once, naming its file and the line, before any GL call, and logs nothing") {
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

TEST("a NUL byte, or a CR that ends no line, anywhere in a stage or an include throws, naming its file and its line, before any GL call") {
    const std::string cut("int before;\nint\0 after;\n", 24);
    writeText(scratch() / "cut.glsl", cut);
    writeText(scratch() / "program" / "cut.glsl", cut);
    writeText(scratch() / "program" / "compute.shader", "#include \"cut.glsl\"\nvoid main() {}\n");
    const std::string stage   = thrown([] { sourceOf("cut.glsl"); });
    const std::string program = thrown([] { Vkm::OpenGL::ComputeShader((scratch() / "program").string()); });
    CHECK(has(stage, (scratch() / "cut.glsl").string() + "', line 2: a NUL byte"));
    CHECK(has(program, (scratch() / "program" / "cut.glsl").string() + "', line 2: a NUL byte"));
    // A line a backslash continues is named by its first.
    const std::string joined = "int a; \\\nint" + std::string(1, '\0') + " b;\n";
    CHECK(has(thrownReading("joined.glsl", joined), "', line 1: a NUL byte"));

    const std::string lone = "', line 2: a CR that ends no line";
    CHECK(has(thrownReading("code.glsl", "int a;\nint b;\r#ifdef A\n"), lone));
    CHECK(has(thrownReading("line.glsl", "int a;\n// b\r#ifdef A\r\n"), lone));
    CHECK(has(thrownReading("block.glsl", "int a;\n/* b\r c */\n"), lone));
    CHECK(has(thrownReading("ended.glsl", "int a; \\\r\nint b;\r\r\n"), "', line 1: a CR that ends no line"));
    writeText(scratch() / "crs" / "lone.glsl", "int a;\nint b;\rint c;\n");
    const std::string included = thrownReading("crs.glsl", "#include \"crs/lone.glsl\"\n");
    CHECK(has(included, (scratch() / "crs/lone.glsl").string() + lone));
    CHECK(Vkm::Test::logText().empty());
}

TEST("an #include followed by code throws, naming its file and its line, before any GL call") {
    writeText(scratch() / "helper.glsl", HELPER);
    const std::string followed = "', line 2: an #include followed by code";
    const std::string code     = thrownReading("code.glsl", "int a;\n#include \"helper.glsl\" int b;\n");
    CHECK(code == "Shader file '" + (scratch() / "code.glsl").string() + followed);
    CHECK(has(thrownReading("past.glsl", "int a;\n#include \"helper.glsl\" /* a */ int b;\n"), followed));
    CHECK(thrownReading("closed.glsl", "#include \"helper.glsl\" /* a */ // b\n").empty());
}

TEST("a `/* */` comment begun after code and not closed on its line throws, naming its file and its line, before any GL call, and one begun after blanks and comments may run on") {
    writeText(scratch() / "helper.glsl", HELPER);
    const std::string open = "', line 2: a /* */ comment begun after code and not closed on its line";
    CHECK(has(thrownReading("code.glsl", "int a;\nint b; /* c\n*/\n"), open));
    CHECK(has(thrownReading("past.glsl", "int a;\nint b; /* c */ /* d\n*/\n"), open));
    CHECK(has(thrownReading("closes.glsl", "/* a\n*/ int b; /* c\n*/\n"), open));
    CHECK(has(thrownReading("directive.glsl", "int a;\n#endif /* c\n*/\n"), open));
    CHECK(has(thrownReading("named.glsl", "int a;\n# /* c\n*/ ifdef B\n"), open));
    CHECK(has(thrownReading("defined.glsl", "int a;\n#define C 1 /* c\n*/\n"), open));
    CHECK(has(thrownReading("include.glsl", "\n#include \"helper.glsl\" /* a,\n   b */\n"), open));
    CHECK(has(thrownReading("joined.glsl", "\n#include \"helper.glsl\" \\\n/* a,\n   b */\n"), open));
    CHECK(Vkm::Test::logText().empty());

    const std::string runs = "int a;\n \t/* b\n*/ /* c */ /* d\n*/ int e; /* f */\n";
    CHECK(writtenOf("runs.glsl", runs) == runs);
}

TEST("a file that ends inside a `/* */` comment throws, naming it and the line the comment begins on, before any GL call") {
    writeText(scratch() / "open.glsl", "int a;\n/* b\nint c;\n");
    writeText(scratch() / "program" / "open.glsl", "int a; /* b */\n/* d\n");
    writeText(scratch() / "program" / "compute.shader", "#include \"open.glsl\"\nvoid main() {}\n");
    const std::string stage   = thrown([] { sourceOf("open.glsl"); });
    const std::string program = thrown([] { Vkm::OpenGL::ComputeShader((scratch() / "program").string()); });
    const std::string inside = ": a /* */ comment never closed";
    CHECK(stage == "Shader file '" + (scratch() / "open.glsl").string() + "', line 2" + inside);
    CHECK(program == "Shader file '" + (scratch() / "program" / "open.glsl").string() + "', line 2" + inside);
    CHECK(has(thrownReading("nested.glsl", "int a;\n/* b\n/* c\nint d;\n"), "', line 2" + inside));
    writeText(scratch() / "continued.glsl", "  \\\n/* b\n");
    CHECK(has(thrown([] { sourceOf("continued.glsl"); }), "', line 1" + inside));
    CHECK(Vkm::Test::logText().empty());
}

TEST("a byte order mark opening a file is dropped, and hides no directive") {
    const std::string mark = "\xEF\xBB\xBF";
    writeText(scratch() / "helper.glsl", mark + HELPER);
    const std::string read = writtenOf("marked.glsl", mark + "#include \"helper.glsl\"\n");
    CHECK(read == HELPED + guarded(2, HELPER) + "#line 2 1\n");
}

TEST("a byte past ASCII outside a comment throws, naming its file and its line, before any GL call, and one in a comment is kept, as is every other byte but a NUL, a lone CR and a quote outside a comment") {
    const std::string comments = "int a;\n// \xC3\xA9\n/* \xC3\xA9\n \xC3\xA9 */ ";
    writeText(scratch() / "accent.glsl", comments + "int b = \\\n    1\xC2\xA0;\n");
    writeText(scratch() / "program" / "marked.glsl", "int a;\n\xEF\xBB\xBFint b;\n");
    writeText(scratch() / "program" / "compute.shader", "#include \"marked.glsl\"\nvoid main() {}\n");
    const std::string stage   = thrown([] { sourceOf("accent.glsl"); });
    const std::string program = thrown([] { Vkm::OpenGL::ComputeShader((scratch() / "program").string()); });
    const std::string byte = ": a byte past ASCII outside a comment";
    CHECK(stage == "Shader file '" + (scratch() / "accent.glsl").string() + "', line 4" + byte);
    CHECK(program == "Shader file '" + (scratch() / "program" / "marked.glsl").string() + "', line 2" + byte);
    for (const char edge : std::string("\x80\xFF")) {
        CHECK(has(thrownReading("before.glsl", edge + std::string("#ifdef A\n")), "', line 1" + byte));
        CHECK(has(thrownReading("after.glsl", "#" + std::string(1, edge) + "ifdef A\n"), "', line 1" + byte));
    }
    CHECK(Vkm::Test::logText().empty());

    // Mesa reads a form feed or a vertical tab as a blank, and NVIDIA does not: the driver's to judge, as every byte of a comment.
    const std::string kept = "\tint a = ~1;\f\v\x01\x1A\x1F\x7F // \xC3\xA9\f\x7F\n";
    const std::string also = "/* \xC3\xA9\v\x01 */ int b;\n";
    CHECK(writtenOf("kept.glsl", kept + also) == kept + also);
}

TEST("a quote outside a comment throws, naming its file and its line, before any GL call, and one in a comment or an include's path is read") {
    const std::string quote =
        ": a quote outside a comment, which only an #include's path, first in its line, may hold";
    CHECK(has(thrownReading("double.glsl", "int a;\n#pragma \"a\"\n"), "', line 2" + quote));
    CHECK(has(thrownReading("single.glsl", "int a;\n#define S 'a'\n"), "', line 2" + quote));
    CHECK(has(thrownReading("joined.glsl", "int a; \\\n\"a\"\n"), "', line 1" + quote));
    CHECK(has(thrownReading("midline.glsl", "int b; #include \"helper.glsl\"\n"), "', line 1" + quote));
    // A driver reads a comment's mark inside quotes as text: the quote before it is read, so it hides nothing.
    CHECK(has(thrownReading("mark.glsl", "int a;\nint b; \"//\" /* c */\n#ifdef A\n"), "', line 2" + quote));
    CHECK(Vkm::Test::logText().empty());

    writeText(scratch() / "helper.glsl", HELPER);
    writeText(scratch() / "commented.glsl", "// \"a\" 'b'\n/* \"a\n' */ #include \"helper.glsl\"\n");
    CHECK(has(sourceOf("commented.glsl"), "float helper()"));
}

TEST("the reload's line carries VKM-OPENGL and the SHADER category") {
    writeText(scratch() / "shaders" / "old.glsl", "int x;\n");

    // The first poll only notes where it starts; a newer write is a change, with no shader live to rebuild.
    setShaderSources({scratch() / "shaders", {}, {}});
    CHECK(Vkm::OpenGL::reloadChangedShaders() == 0u);
    writeText(scratch() / "shaders" / "new.glsl", "int x;\n");
    const fs::file_time_type later = fs::file_time_type::clock::now() + std::chrono::hours(1);
    fs::last_write_time(scratch() / "shaders" / "new.glsl", later);
    CHECK(Vkm::OpenGL::reloadChangedShaders() == 0u);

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

TEST("a folder without a stage throws once, naming the file, before any GL call, and logs nothing") {
    writeText(scratch() / "half" / "vertex.shader", "void main() {}\n");
    const std::string graphics = thrown([] { Vkm::OpenGL::Shader((scratch() / "half").string()); });
    const std::string compute  = thrown([] { Vkm::OpenGL::ComputeShader((scratch() / "half").string()); });
    CHECK(has(graphics, (scratch() / "half" / "fragment.shader").string()));
    CHECK(has(compute, (scratch() / "half" / "compute.shader").string()));
    CHECK(Vkm::Test::logText().empty());
}

TEST("a reload's walk passes over a folder it may not read, and still sees a change beside it") {
    const fs::path shaders = scratch() / "shaders";
    const fs::path locked  = shaders / "locked";
    writeText(shaders / "seen.glsl", "int x;\n");
    fs::create_directories(locked);
    fs::permissions(locked, fs::perms::none);
    std::error_code ec;
    fs::directory_iterator probe(locked, ec);
    if (!ec) {
        fs::permissions(locked, fs::perms::owner_all);
        Vkm::Test::skip("a folder with no permissions is still read here, as by root");
    }

    setShaderSources({shaders, {}, {}});
    const std::string first = thrown([] { Vkm::OpenGL::reloadChangedShaders(); });
    fs::last_write_time(shaders / "seen.glsl", fs::file_time_type::clock::now() + std::chrono::hours(1));
    const std::string later = thrown([] { Vkm::OpenGL::reloadChangedShaders(); });
    fs::permissions(locked, fs::perms::owner_all);
    CHECK(first.empty());
    CHECK(later.empty());
    CHECK(Vkm::Test::countInLog("Reloaded 0 shader") == 1);
}

TEST("a poll back under a root walked before starts its walk anew, so a write made while away is no change") {
    const fs::path first  = scratch() / "first";
    const fs::path second = scratch() / "second";
    writeText(first / "a.glsl", "int a;\n");
    writeText(second / "b.glsl", "int b;\n");
    setShaderSources({first, {}, {}});
    CHECK(Vkm::OpenGL::reloadChangedShaders() == 0u);
    setShaderSources({second, {}, {}});
    CHECK(Vkm::OpenGL::reloadChangedShaders() == 0u);
    const fs::file_time_type later = fs::file_time_type::clock::now() + std::chrono::hours(1);
    fs::last_write_time(first / "a.glsl", later);

    setShaderSources({first, {}, {}});
    CHECK(Vkm::OpenGL::reloadChangedShaders() == 0u);
    CHECK(Vkm::Test::logText().empty());
    fs::last_write_time(first / "a.glsl", later + std::chrono::hours(1));
    CHECK(Vkm::OpenGL::reloadChangedShaders() == 0u);
    CHECK(Vkm::Test::countInLog("Reloaded 0 shader") == 1);
}

TEST("an include not beside its file is read from the include folder under the root, and one beside it first") {
    writeText(scratch() / "shaders" / "include" / "camera.glsl", "int shared;\n");
    const std::string includes = "#include \"camera.glsl\"\n#include \"local.glsl\"\n";
    writeText(scratch() / "shaders" / "sky" / "compute.shader", includes);
    writeText(scratch() / "shaders" / "sky" / "local.glsl", "int local;\n");
    setShaderSources({scratch() / "shaders", "include", {}});
    const std::string sky = stageOf(scratch() / "shaders" / "sky" / "compute.shader");
    CHECK(has(sky, "int shared;\n"));
    CHECK(has(sky, "int local;\n"));

    // Beside the including file, a name is that file's, the include folder's left unread.
    writeText(scratch() / "shaders" / "sky" / "camera.glsl", "int own;\n");
    const std::string own = stageOf(scratch() / "shaders" / "sky" / "compute.shader");
    CHECK(has(own, "int own;\n"));
    CHECK(!has(own, "int shared;"));
}

TEST("with no include folder, an include not beside its file throws, naming it where it was looked for") {
    writeText(scratch() / "shaders" / "include" / "camera.glsl", "int shared;\n");
    writeText(scratch() / "shaders" / "sky" / "compute.shader", "#include \"camera.glsl\"\n");
    setShaderSources({scratch() / "shaders", {}, {}});
    const std::string why = thrown([] {
        stageOf(scratch() / "shaders" / "sky" / "compute.shader");
    });
    CHECK(has(why, (scratch() / "shaders" / "sky" / "camera.glsl").string()));
}

TEST("a program's folder is read from under the root, and its failure names it there") {
    writeText(scratch() / "shaders" / "half" / "vertex.shader", "void main() {}\n");
    setShaderSources({scratch() / "shaders", {}, {}});
    const std::string graphics = thrown([] { Vkm::OpenGL::Shader("half"); });
    CHECK(has(graphics, (scratch() / "shaders" / "half" / "fragment.shader").string()));
}
