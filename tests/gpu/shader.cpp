// How programs are built, checked, given uniforms and rebuilt, on a real context.

#include <EGL/egl.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <numeric>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/detail/shader_preprocess.h"
#include "vkm_opengl/shader/compute_shader.h"
#include "vkm_opengl/shader/shader.h"
#include "vkm_opengl/shader/shader_builds.h"
#include "vkm_opengl/shader/shader_sources.h"

#include "gpu/context.h"
#include "refused.h"
#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

using namespace Vkm::OpenGL;
using Vkm::OpenGLTest::REFUSED;
using Vkm::Test::scratch;
using Vkm::Test::writeText;

namespace {

namespace fs = std::filesystem;

constexpr const char* WORKS    = "layout(local_size_x = 1) in;\nvoid main() {}\n";
constexpr const char* BROKEN   = "layout(local_size_x = 1) in;\nvoid main() { not glsl }\n";
constexpr const char* UNLINKED = "layout(local_size_x = 1) in;\nvoid helper();\nvoid main() { helper(); }\n";

constexpr const char* UNIFORMS = R"(layout(local_size_x = 1) in;
layout(std430, binding = 0) buffer Sink { float sink[]; };
uniform vec4 v4;
uniform vec3 v3;
uniform vec2 v2;
uniform float f;
uniform mat4 m4;
uniform mat3 m3;
uniform int i1;
uniform ivec2 i2;
uniform ivec3 i3;
void main() {
    sink[0] = v4.x + v3.x + v2.x + f + m4[0][0] + m3[0][0] + float(i1 + i2.x + i3.x);
}
)";  ///< Each uniform is read, so each is active.

constexpr int SLOW_LINES = 1000;  ///< Enough for a driver to be compiling them still once it is done with WORKS.

void writeNewer(const fs::path& file, const std::string& text) {
    static int s_written = 0;
    writeText(file, text);
    fs::last_write_time(file, fs::file_time_type::clock::now() + std::chrono::hours(++s_written));
}

void writeCompute(const fs::path& folder, const std::string& source) {
    writeNewer(folder / "compute.shader", source);
}

ComputeShader programOf(const std::string& name, const char* source) {
    const fs::path folder = scratch() / "shaders" / name;
    writeCompute(folder, source);
    return ComputeShader(folder.string());
}

std::string thrownBy(const std::function<void()>& build) {
    try {
        build();
    } catch (const std::runtime_error& error) {
        return error.what();
    }
    return {};
}

std::string slowSource() {
    // Another text each time, or the driver may have it from its cache.
    std::string source = "layout(local_size_x = 1) in;\nlayout(std430, binding = 0) buffer Sink { vec4 sink; };\nvoid main() {\n    vec4 v = sink;\n";
    std::random_device random;
    for (int i = 0; i < SLOW_LINES; ++i) source += "    v = sin(v.yzwx * " + std::to_string(random() % 1000) + ".5) + v * v.x;\n";
    return source + "    sink = v;\n}\n";
}

size_t countOf(const std::string& text, const std::string& what) {
    size_t count = 0;
    for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + 1)) ++count;
    return count;
}

struct Stage {
    std::string name;
    std::string text;
    std::string named;  ///< The forms in which a driver may name the error's place, separated by '|'.
};

std::string lineForms(uint32_t at, uint32_t source = 1) {
    const std::string number = std::to_string(at);
    const std::string file   = std::to_string(source);
    // As NVIDIA writes it, then as Mesa does.
    return file + "(" + number + ") :|" + file + ":" + number + "(";
}

std::string misnamed(const std::vector<Stage>& stages, const std::string& included) {
    std::string wrong;
    for (const Stage& stage : stages) {
        const fs::path folder = scratch() / "shaders" / stage.name;
        writeText(folder / "inc.glsl", included);
        writeCompute(folder, stage.text);
        const std::string why = thrownBy([&folder] { ComputeShader shader(folder.string()); });
        bool named = false;
        std::istringstream forms(stage.named);
        for (std::string form; std::getline(forms, form, '|');) {
            named = named || why.find(form) != std::string::npos;
        }
        if (!named) wrong += stage.name + ": " + why + "\n";
    }
    return wrong;
}

void addPiece(std::vector<std::string>& lines, std::mt19937& random, uint32_t& declared) {
    const std::string name     = std::to_string(declared++);
    const std::string variable = "float g" + name + " = 1.0;";
    const size_t split = 1 + random() % (variable.size() - 1);
    // GLSL accepts each, and a careless preprocessor misreads it.
    const std::vector<std::vector<std::string>> pieces = {
        {variable.substr(0, split) + "\\", variable.substr(split)},
        {"/* a" + name + " \xC3\xA9", " * b\f\v", " */ " + variable},
        {"// /* #include \"none.glsl\" \xC3\xA9\x01\x7F"},
        {"#ifdef NONE", "float g" + name + ";", "/* c */ #else", variable, "#endif"},
        {"/* c */\t#define D" + name + "\t~1"},
    };
    const std::vector<std::string>& piece = pieces[random() % pieces.size()];
    lines.insert(lines.end(), piece.begin(), piece.end());
}

std::vector<float> floatsOf(const ShaderBase& shader, const char* name, int count) {
    std::vector<float> values(static_cast<size_t>(count));
    const GLint location = glGetUniformLocation(shader.id(), name);
    glGetnUniformfv(shader.id(), location, count * static_cast<GLsizei>(sizeof(float)), values.data());
    return values;
}

std::vector<int32_t> intsOf(const ShaderBase& shader, const char* name, int count) {
    std::vector<int32_t> values(static_cast<size_t>(count));
    const GLint location = glGetUniformLocation(shader.id(), name);
    glGetnUniformiv(shader.id(), location, count * static_cast<GLsizei>(sizeof(int32_t)), values.data());
    return values;
}

} // namespace

TEST("a stage that does not compile throws with the driver's message") {
    Vkm::OpenGLTest::requireContext();
    const fs::path folder = scratch() / "shaders" / "broken";
    writeCompute(folder, BROKEN);
    const std::string why  = thrownBy([&folder] { ComputeShader shader(folder.string()); });
    const std::string said = "Shader 'broken' failed to compile its compute stage: ";
    CHECK(why.rfind(said, 0) == 0u);
    CHECK(why.size() > said.size());
    CHECK(Vkm::Test::logText().empty());
}

TEST("an error in an include is reported at the include's own line") {
    Vkm::OpenGLTest::requireContext();
    const fs::path folder = scratch() / "shaders" / "included";
    writeText(folder / "broken.glsl", "float fine() { return 1.0; }\nfloat broken() { return missing; }\n");
    writeCompute(folder, "#include \"broken.glsl\"\nlayout(local_size_x = 1) in;\nvoid main() {}\n");
    const std::string why = thrownBy([&folder] { ComputeShader shader(folder.string()); });
    const auto has = [&why](const std::string& text) { return why.find(text) != std::string::npos; };
    // NVIDIA writes the place as 2(2), and Mesa as 2:2(column).
    const bool lineNamed = has("2(2)") || has("2:2(");
    CHECK(lineNamed);
    const std::string stage   = fs::canonical(folder / "compute.shader").string();
    const std::string include = fs::canonical(folder / "broken.glsl").string();
    const std::string files   = "1 '" + stage + "', 2 '" + include + "'";
    CHECK(has("Its files by number: 0 the version, the prelude and the defines, " + files));
}

TEST("an include that changed is compiled again, even if the driver cached the old build") {
    Vkm::OpenGLTest::requireContext();
    const std::vector<std::pair<std::string, std::string>> stages = {
        {"cached", "int x;\n"},
        {"commented", "// #include \"old.glsl\"\nint x;\n"},
    };
    for (const auto& [name, before] : stages) {
        const fs::path folder = scratch() / "shaders" / name;
        writeText(folder / "inc.glsl", "float a;\n");
        writeCompute(folder, before + "#include \"inc.glsl\"\n" + WORKS);
        CHECK(thrownBy([&folder] { ComputeShader shader(folder.string()); }).empty());
        writeText(folder / "inc.glsl", "float a;\n#error added\n");
        const std::string why = thrownBy([&folder] { ComputeShader shader(folder.string()); });
        CHECK(why.find("added") != std::string::npos);
    }
}

TEST("an error's line is right in a file with CR LF line ends and continued lines") {
    Vkm::OpenGLTest::requireContext();
    const fs::path    folder = scratch() / "shaders" / "crlf";
    const std::string twice  = "#define TWICE(x) \\\r\n    ((x) * 2.0)\r\n";
    writeCompute(folder, twice + "layout(local_size_x = 1) in;\r\nvoid main() { float x = missing; }\r\n");
    const std::string why = thrownBy([&folder] { ComputeShader shader(folder.string()); });
    // NVIDIA writes the place as 1(4), and Mesa as 1:4(column).
    const bool lineNamed = why.find("1(4)") != std::string::npos || why.find("1:4(") != std::string::npos;
    CHECK(lineNamed);
}

TEST("an error's line is right even where drivers read the #if groups differently") {
    Vkm::OpenGLTest::requireContext();
    const std::string body = "layout(local_size_x = 1) in;\nvoid main() {}\n";
    // In a group that it skips, Mesa reads a directive in the middle of a line, and one that runs into the next word (#ifndefDEBUG). NVIDIA reads neither, so it compiles an include that Mesa skips.
    const std::string inc     = "#include \"inc.glsl\"\n";
    const std::string undef   = "#ifdef UNDEF\n";
    const std::string midline = undef + "x #ifdef Y\n#endif\n" + inc + undef + "x #endif\n#endif\n";
    const std::string prefix  = "#if 0\n#ifndefDEBUG\n#endif\n" + inc + "#if 0\n#endifX\n#endif\n";
    // In a group that it skips, NVIDIA opens no comment after code, so the preprocessor refuses one that is left open there.
    const std::string after = "#ifdef LEGACY\nfloat legacy(); /* was:\n#ifdef FAST\n */\n#endif\n";
    const std::string alone = "#ifdef LEGACY\n/* was:\n#ifdef FAST\n */\n#endif\n" + inc;
    const std::string error = "float e = missing;\n";
    const std::string typo  = "#ifdefUNDEF\n" + inc + "#endif\nvoid main() { int a = ; }\n";
    const std::vector<Stage> stages = {
        // NVIDIA refuses #ifdefUNDEF at its line. Mesa reads it as #ifdef UNDEF.
        {"typo", typo, lineForms(1) + "|" + lineForms(4)},
        {"prefix", prefix + error + body, lineForms(8)},
        {"midline", midline + error + body, lineForms(8)},
        {"after", after + inc + error + body, "compute.shader', line 2: "},
        {"alone", alone + error + body, lineForms(7)},
    };
    CHECK(misnamed(stages, "const int INC = 1;\n") == "");
}

TEST("a file that is included twice is compiled once, even after an #if group that drivers read differently") {
    Vkm::OpenGLTest::requireContext();
    const std::string body = "layout(local_size_x = 1) in;\nvoid main() {}\n";
    const std::string inc  = "#include \"inc.glsl\"\n";
    // Mesa skips the first include here, and NVIDIA compiles it. Each keeps the copy that it compiles first.
    const std::string undef   = "#ifdef UNDEF\n";
    const std::string midline = undef + "x #ifdef Y\n#endif\n" + inc + undef + "x #endif\n#endif\n";
    for (const std::string& before : {midline, inc}) {
        const fs::path twice = scratch() / "shaders" / "twice";
        writeText(twice / "inc.glsl", "const int INC = 1;\n");
        writeCompute(twice, before + inc + "const int b = INC;\n" + body);
        CHECK(thrownBy([&twice] { ComputeShader shader(twice.string()); }).empty());
    }
}

TEST("an error on the line that ends a skipped #if group is reported at that line") {
    Vkm::OpenGLTest::requireContext();
    const std::string body    = "#include \"inc.glsl\"\nlayout(local_size_x = 1) in;\nvoid main() {}\n";
    const std::string skipped = "#ifdef NONE\nint b;\n";
    const std::vector<Stage> stages = {
        {"else", skipped + "#else x\n#endif\n" + body, lineForms(3)},
        {"endif", skipped + "#endif x\n" + body, lineForms(3)},
    };
    CHECK(misnamed(stages, "const int INC = 1;\n") == "");
}

TEST("an include whose #if and #endif do not balance is an error at that include") {
    Vkm::OpenGLTest::requireContext();
    const std::string body = "layout(local_size_x = 1) in;\nvoid main() {}\n";
    const std::string inc  = "#include \"inc.glsl\"\n";
    const std::string used = "int x;\n" + inc + body;
    // The stray #else continues the guard's own group. Without the check, the rest of the copy would be dropped without a word.
    const std::string stray = "float a;\n#else\nfloat b;\n";
    CHECK(misnamed({{"else", used, lineForms(2)}, {"twice", inc + inc + body, lineForms(1)}}, stray) == "");
    CHECK(misnamed({{"elif", used, lineForms(2)}}, "float a;\n#elif 1\nfloat b;\n") == "");
    const std::string ends = "float a;\n#endif\nfloat b;\n";
    CHECK(misnamed({{"endif", used, lineForms(2)}}, ends) == "");
    // A group left open that the compile skips, one that it takes, and a file that closes its includer's group.
    const std::string opened = "#ifndef NONE\nfloat a;\n";
    CHECK(misnamed({{"open", used, lineForms(2)}}, "#ifdef NONE\nfloat a;\n") == "");
    CHECK(misnamed({{"taken", used, lineForms(2)}}, opened) == "");
    CHECK(misnamed({{"closes", "int x;\n#ifdef NONE\n" + inc + body, lineForms(3)}}, ends) == "");
    // Included by another include, a stray #else is reported in that file, and the other two at the stage's own include.
    const std::string nested = "#include \"mid.glsl\"\n" + body;
    for (const char* name : {"nested", "nestedEnds", "nestedOpened"}) {
        writeText(scratch() / "shaders" / name / "mid.glsl", "int y;\n" + inc);
    }
    CHECK(misnamed({{"nested", nested, lineForms(2, 2)}}, stray) == "");
    CHECK(misnamed({{"nestedEnds", nested, lineForms(1)}}, ends) == "");
    CHECK(misnamed({{"nestedOpened", nested, lineForms(1)}}, opened) == "");
}

TEST("in stages made at random, an error is always reported at its own file and line") {
    Vkm::OpenGLTest::requireContext();
    const std::vector<std::string> names   = {"compute.shader", "a.glsl", "b.glsl"};
    const std::vector<std::string> rests   = {"", " // a", " /* a */"};
    const std::vector<std::string> outside = {"float s\xC3\xA9;", "#pragma \"q\"", "// r\rfloat s;"};
    // What an include stands in: no group, one that the compile skips, one that it takes, or one that each driver reads in its own way.
    using Group = std::pair<std::vector<std::string>, std::vector<std::string>>;
    const std::vector<Group> groups = {
        {{}, {}},
        {{"#ifdef NONE"}, {"#endif"}},
        {{"#ifndef NONE"}, {"#endif"}},
        {{"#if 0", "float h;", "#else"}, {"#endif"}},
        {{"#ifdef NONE", "x #ifdef Y", "#endif"}, {"#ifdef NONE", "x #endif", "#endif"}},
        {{"#if 0", "#ifndefDEBUG", "#endif"}, {"#if 0", "#endifX", "#endif"}},
    };
    std::mt19937 random(11);  // The seed is fixed, so that each run makes the same stages.
    uint32_t declared = 0;
    for (uint32_t stage = 0; stage < 100; ++stage) {
        // The stage includes a.glsl, which may include b.glsl. One file holds the fault. Below 6 it is an error in the code, where 5 may put it after a group that the compile skips. 6 is a comment left open after code, 7 is code after an include, 8 is a byte that a file may not hold, and 9 is a comment never closed.
        const uint32_t files  = 2 + random() % 2;
        const uint32_t faulty = random() % files;
        const uint32_t fault  = random() % 10;
        const fs::path folder = scratch() / "shaders" / ("generated" + std::to_string(stage));
        size_t line = 0;
        for (uint32_t file = 0; file < files; ++file) {
            std::vector<std::string> lines;
            bool included = false;
            const auto includes = [&](const std::string& name) {
                lines.push_back("#include \"" + name + "\"" + rests[random() % rests.size()]);
                included = true;
            };
            const uint32_t pieces  = 1 + random() % 6;
            const uint32_t plainAt = random() % (pieces + 1);
            const uint32_t faultAt = random() % (pieces + 1);
            for (uint32_t piece = 0; piece <= pieces; ++piece) {
                // Every file but the last includes the next one once outside any group, so that an error in it is compiled.
                const bool next = file + 1 < files;
                if (next && piece == plainAt) includes(names[file + 1]);
                if (next && random() % 3 == 0) {
                    const Group& group = groups[random() % groups.size()];
                    lines.insert(lines.end(), group.first.begin(), group.first.end());
                    includes(names[file + 1]);
                    lines.insert(lines.end(), group.second.begin(), group.second.end());
                }
                if (random() % 8 == 0) includes(names[random() % (file + 1)]);
                if (piece == faultAt && file == faulty && fault < 9) {
                    // Only in the stage, which no include copies again, and only before its first include.
                    const bool ends = fault == 5 && file == 0 && !included;
                    if (ends) lines.insert(lines.end(), {"#ifdef NONE", "#endif x"});
                    if (fault < 6 && !ends) lines.push_back("float e = missing;");
                    if (fault == 6) lines.push_back("float k; /* open");
                    if (fault == 7) lines.push_back("#include \"none.glsl\" float z;");
                    if (fault == 8) lines.push_back(outside[random() % outside.size()]);
                    line = lines.size();
                }
                if (piece < pieces) addPiece(lines, random, declared);
            }
            if (file == 0) lines.insert(lines.end(), {"layout(local_size_x = 1) in;", "void main() {}"});
            if (file == faulty && fault == 9) {
                lines.push_back("/* open");
                line = lines.size();
            }
            const std::string end = random() % 10 < 3 ? "\r\n" : "\n";
            std::string text = random() % 10 == 0 ? "\xEF\xBB\xBF" : "";
            for (const std::string& written : lines) text += written + end;
            writeText(folder / names[file], text);
        }
        const std::string why    = thrownBy([&folder] { ComputeShader shader(folder.string()); });
        const std::string number = std::to_string(faulty + 1);
        const std::string at     = std::to_string(line);
        const auto has = [&why](const std::string& text) { return why.find(text) != std::string::npos; };
        // NVIDIA writes a place as 1(5) : error. Mesa writes 1:5(column): error, or preprocessor error. The preprocessor writes 'file', line 5.
        const size_t errors = countOf(why, ": error") + countOf(why, "preprocessor error");
        const bool named    = fault < 6
            ? (has(number + "(" + at + ") :") || has(number + ":" + at + "(")) && errors == 1
            : has(names[faulty] + "', line " + at + ": ");
        const std::string stageAt = folder.filename().string() + ", file " + number + " line " + at;
        CHECK((named ? "" : stageAt + ": " + why) == "");
    }
}

TEST("a program that does not link throws with the driver's message and its files") {
    Vkm::OpenGLTest::requireContext();
    const fs::path folder = scratch() / "shaders" / "unlinked";
    writeCompute(folder, UNLINKED);
    const std::string why  = thrownBy([&folder] { ComputeShader shader(folder.string()); });
    const std::string said = "Shader 'unlinked' failed to link: ";
    CHECK(why.rfind(said, 0) == 0u);
    CHECK(why.size() > said.size());
    const std::string stage = fs::canonical(folder / "compute.shader").string();
    const std::string files = "Its files by number: 0 the version, the prelude and the defines, 1 '";
    CHECK(why.find(files + stage + "'") != std::string::npos);
    CHECK(Vkm::Test::logText().empty());
}

TEST("a program's label and errors use its folder's name, with or without a trailing slash") {
    Vkm::OpenGLTest::requireContext();
    const auto labelOf = [](const ShaderBase& shader) {
        char    label[64] = {};
        GLsizei length    = 0;
        glGetObjectLabel(GL_PROGRAM, shader.id(), sizeof(label), &length, label);
        return std::string(label, static_cast<size_t>(length));
    };
    const fs::path folder = scratch() / "shaders" / "sky";
    writeCompute(folder, WORKS);
    CHECK(labelOf(ComputeShader(folder.string())) == "sky");
    CHECK(labelOf(ComputeShader(folder.string() + "/")) == "sky");

    writeCompute(folder, BROKEN);
    const std::string why = thrownBy([&folder] { ComputeShader shader(folder.string() + "/"); });
    CHECK(why.rfind("Shader 'sky' failed to compile its compute stage: ", 0) == 0u);
}

TEST("after compiling in parallel, each call starts or checks one program") {
    Vkm::OpenGLTest::requireContext();
    if (!compileInParallel()) Vkm::Test::skip("the driver compiles nothing in parallel");
    const ComputeShader works  = programOf("works", WORKS);
    const ComputeShader broken = programOf("broken", BROKEN);
    CHECK(countShaders().live == 2u);
    CHECK(countShaders().unchecked == 2u);

    CHECK(startNextShader());
    CHECK(startNextShader());
    CHECK(!startNextShader());
    CHECK(countShaders().unchecked == 2u);

    WAIT_FOR(checkNextShader());
    CHECK(countShaders().unchecked == 1u);
    const std::string why = thrownBy([] { checkNextShader(); });
    CHECK(why.rfind("Shader 'broken' failed to compile its compute stage: ", 0) == 0u);
    CHECK(countShaders().unchecked == 0u);
    CHECK(!checkNextShader());
}

TEST("checkNextShader() checks no program while the driver compiles another") {
    Vkm::OpenGLTest::requireContext();
    if (!compileInParallel()) Vkm::Test::skip("the driver compiles nothing in parallel");
    const ComputeShader works = programOf("works", WORKS);
    const ComputeShader slow  = programOf("slow", slowSource().c_str());
    while (startNextShader()) {}
    WAIT_FOR(checkNextShader());
    CHECK(countShaders().compiling == 0u);
}

TEST("the first use of a program waits until the driver compiles none") {
    Vkm::OpenGLTest::requireContext();
    if (!compileInParallel()) Vkm::Test::skip("the driver compiles nothing in parallel");
    const ComputeShader works = programOf("works", WORKS);
    const ComputeShader slow  = programOf("slow", slowSource().c_str());
    while (startNextShader()) {}
    works.dispatch(1, 1, 1);
    CHECK(countShaders().compiling == 0u);
    CHECK(countShaders().unchecked == 1u);
}

TEST("a program used or checked before it is started is built alone") {
    Vkm::OpenGLTest::requireContext();
    if (!compileInParallel()) Vkm::Test::skip("the driver compiles nothing in parallel");
    const ComputeShader checked = programOf("checked", WORKS);
    const ComputeShader waiting = programOf("waiting", WORKS);
    const ComputeShader used    = programOf("used", WORKS);
    CHECK(checkNextShader());
    used.dispatch(1, 1, 1);
    CHECK(countShaders().unchecked == 1u);
    CHECK(startNextShader());
    CHECK(!startNextShader());
}

TEST("parallel compiling does not carry over to a new context") {
    Vkm::OpenGLTest::requireContext();
    if (!compileInParallel()) Vkm::Test::skip("the driver compiles nothing in parallel");
    Vkm::OpenGLTest::requireNewContext();
    const std::string why = thrownBy([] { programOf("broken", BROKEN); });
    CHECK(why.rfind("Shader 'broken' failed to compile its compute stage: ", 0) == 0u);
    const ComputeShader works = programOf("works", WORKS);
    CHECK(countShaders().unchecked == 0u);
}

TEST("every uniform setter sets its uniform") {
    Vkm::OpenGLTest::requireContext();
    ComputeShader shader = programOf("uniforms", UNIFORMS);
    shader.setUniform4f("v4", 1.0f, 2.0f, 3.0f, 4.0f);
    CHECK(floatsOf(shader, "v4", 4) == std::vector<float>{1.0f, 2.0f, 3.0f, 4.0f});
    shader.setUniform4fv("v4", glm::vec4(5.0f, 6.0f, 7.0f, 8.0f));
    CHECK(floatsOf(shader, "v4", 4) == std::vector<float>{5.0f, 6.0f, 7.0f, 8.0f});
    shader.setUniform3f("v3", 1.0f, 2.0f, 3.0f);
    CHECK(floatsOf(shader, "v3", 3) == std::vector<float>{1.0f, 2.0f, 3.0f});
    shader.setUniform3fv("v3", glm::vec3(4.0f, 5.0f, 6.0f));
    CHECK(floatsOf(shader, "v3", 3) == std::vector<float>{4.0f, 5.0f, 6.0f});
    shader.setUniform2f("v2", 1.0f, 2.0f);
    CHECK(floatsOf(shader, "v2", 2) == std::vector<float>{1.0f, 2.0f});
    shader.setUniform2fv("v2", glm::vec2(3.0f, 4.0f));
    CHECK(floatsOf(shader, "v2", 2) == std::vector<float>{3.0f, 4.0f});
    shader.setUniform1f("f", 5.0f);
    CHECK(floatsOf(shader, "f", 1) == std::vector<float>{5.0f});

    std::vector<float> counting(16);
    std::iota(counting.begin(), counting.end(), 1.0f);
    shader.setUniformMatrix4fv("m4", glm::make_mat4(counting.data()));
    CHECK(floatsOf(shader, "m4", 16) == counting);
    shader.setUniformMatrix3fv("m3", glm::make_mat3(counting.data()));
    CHECK(floatsOf(shader, "m3", 9) == std::vector<float>(counting.begin(), counting.begin() + 9));

    shader.setUniform1i("i1", 7);
    CHECK(intsOf(shader, "i1", 1) == std::vector<int32_t>{7});
    shader.setUniform2i("i2", 8, 9);
    CHECK(intsOf(shader, "i2", 2) == std::vector<int32_t>{8, 9});
    shader.setUniform3iv("i3", glm::ivec3(10, 11, 12));
    CHECK(intsOf(shader, "i3", 3) == std::vector<int32_t>{10, 11, 12});
}

TEST("a uniform is sent again only when its value changed") {
    Vkm::OpenGLTest::requireContext();
    ComputeShader shader = programOf("uniforms", UNIFORMS);
    shader.setUniform1f("f", 1.0f);
    shader.setUniform1f("f", 2.0f);
    CHECK(floatsOf(shader, "f", 1) == std::vector<float>{2.0f});
    glm::mat4 matrix(1.0f);
    shader.setUniformMatrix4fv("m4", matrix);
    matrix[3][3] = 2.0f;
    shader.setUniformMatrix4fv("m4", matrix);
    CHECK(floatsOf(shader, "m4", 16)[15] == 2.0f);

    // Set without the library's knowledge, so its own repeated set makes no GL call.
    glProgramUniform1f(shader.id(), glGetUniformLocation(shader.id(), "f"), 9.0f);
    shader.setUniform1f("f", 2.0f);
    CHECK(floatsOf(shader, "f", 1) == std::vector<float>{9.0f});
}

TEST("a program uses the geometry stage that its folder holds") {
    Vkm::OpenGLTest::requireContext();
    const fs::path folder = scratch() / "shaders" / "geometry";
    writeText(folder / "vertex.shader", "void main() { gl_Position = vec4(0.0); }\n");
    const std::string points = "layout(points) in;\nlayout(points, max_vertices = 3) out;\n";
    writeText(folder / "geometry.shader", points + "void main() { EmitVertex(); }\n");
    writeText(folder / "fragment.shader", "out vec4 color;\nvoid main() { color = vec4(1.0); }\n");
    const Shader shader(folder.string());
    GLint vertices = 0;
    glGetProgramiv(shader.id(), GL_GEOMETRY_VERTICES_OUT, &vertices);
    CHECK(vertices == 3);
}

TEST("a uniform is sent again after a reload, even with the same value") {
    Vkm::OpenGLTest::requireContext();
    const fs::path shaders = scratch() / "shaders";
    setShaderSources({shaders, {}, {}});
    ComputeShader shader = programOf("uniforms", UNIFORMS);
    CHECK(reloadChangedShaders(lookAtShaderFiles()) == 0u);
    shader.setUniform1f("f", 5.0f);

    writeCompute(shaders / "uniforms", UNIFORMS);
    REQUIRE(reloadChangedShaders(lookAtShaderFiles()) == 1u);
    CHECK(floatsOf(shader, "f", 1) == std::vector<float>{0.0f});
    shader.setUniform1f("f", 5.0f);
    CHECK(floatsOf(shader, "f", 1) == std::vector<float>{5.0f});
}

TEST("hasUniform() logs nothing, and setting a uniform that does not exist warns once") {
    Vkm::OpenGLTest::requireContext();
    ComputeShader shader = programOf("uniforms", UNIFORMS);
    CHECK(shader.hasUniform("f"));
    CHECK(!shader.hasUniform("absent"));
    CHECK(Vkm::Test::logText().empty());

    shader.setUniform1f("missing", 1.0f);
    shader.setUniform1f("missing", 2.0f);
    CHECK(Vkm::Test::countInLog("uniform 'missing' does not exist") == 1);
}

TEST("a program refuses a uniform name that is null") {
    Vkm::OpenGLTest::requireChildContext();
    const auto asked = [](bool set) {
        return Vkm::Test::inChild([set] {
            Vkm::OpenGLTest::requireContext();
            ComputeShader shader = programOf("uniforms", UNIFORMS);
            if (set) shader.setUniform1f(nullptr, 1.0f);
            else     CHECK(!shader.hasUniform(nullptr));
            CHECK(glGetError() == GL_NO_ERROR);
        });
    };
    CHECK(asked(true) == REFUSED);
    CHECK(asked(false) == REFUSED);
    CHECK(Vkm::Test::countInLog("shader 'uniforms' asked for a uniform by null") == 2);
}

TEST("a program made without a context is refused, and calls on it do nothing") {
    Vkm::OpenGLTest::requireChildContext();
    const Vkm::Test::Ended ended = Vkm::Test::inChild([] {
        Vkm::OpenGLTest::requireContext();
        const fs::path folder = scratch() / "shaders" / "none";
        writeCompute(folder, UNIFORMS);
        const fs::path drawnFolder = scratch() / "shaders" / "drawn";
        writeText(drawnFolder / "vertex.shader", "void main() { gl_Position = vec4(0.0); }\n");
        writeText(drawnFolder / "fragment.shader", "out vec4 color;\nvoid main() { color = vec4(1.0); }\n");
        writeCompute(scratch() / "shaders" / "bound", WORKS);
        // The library binds this program, so a later call that binds no program in its place would show.
        const ComputeShader bound((scratch() / "shaders" / "bound").string());
        bound.dispatch(1);
        const EGLDisplay display = eglGetCurrentDisplay();
        const EGLContext context = eglGetCurrentContext();
        Vkm::OpenGLTest::dropContext();
        ComputeShader shader(folder.string());
        const Shader drawn(drawnFolder.string());
        eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context);
        CHECK(shader.id() == 0u);
        shader.dispatch(1);
        shader.setUniform1f("f", 1.0f);
        CHECK(!shader.hasUniform("f"));
        drawn.bind();
        GLint current = 0;
        glGetIntegerv(GL_CURRENT_PROGRAM, &current);
        CHECK(static_cast<GLuint>(current) == bound.id());
        CHECK(glGetError() == GL_NO_ERROR);
    });
    CHECK(ended == REFUSED);
    CHECK(Vkm::Test::countInLog("a GL object handed no name") == (Vkm::Log::ASSERTS ? 1 : 2));
    // With the asserts on, the child stops before any of these calls.
    const int calls = Vkm::Log::ASSERTS ? 0 : 1;
    CHECK(Vkm::Test::countInLog("dispatch on a program holding no name") == calls);
    CHECK(Vkm::Test::countInLog("uniformLocation on a program holding no name") == 2 * calls);
    CHECK(Vkm::Test::countInLog("bind on a program holding no name") == calls);
}

TEST("a reload that does not compile keeps the last good program until one does") {
    Vkm::OpenGLTest::requireContext();
    const fs::path shaders = scratch() / "shaders";
    writeCompute(shaders / "reloaded", WORKS);
    setShaderSources({shaders, {}, {}});
    const ComputeShader shader("reloaded");
    const uint32_t first = shader.id();
    CHECK(reloadChangedShaders(lookAtShaderFiles()) == 0u);

    writeCompute(shaders / "reloaded", BROKEN);
    CHECK(reloadChangedShaders(lookAtShaderFiles()) == 0u);
    CHECK(shader.id() == first);
    CHECK(Vkm::Test::countInLog("keeping the previous program") == 1);
    shader.dispatch(1);

    writeCompute(shaders / "reloaded", WORKS);
    CHECK(reloadChangedShaders(lookAtShaderFiles()) == 1u);
    CHECK(shader.id() != first);
    shader.dispatch(1);
    CHECK(glIsProgram(first) == GL_FALSE);
}

TEST("setShaderSources() is refused while a program exists") {
    const auto taken = [] {
        Vkm::OpenGLTest::requireContext();
        setShaderSources({scratch() / "shaders", {}, {}});
        CHECK(shaderSources().root == scratch() / "shaders");
        { const ComputeShader works = programOf("works", WORKS); }
        setShaderSources({scratch() / "other", {}, {}});
        CHECK(shaderSources().root == scratch() / "other");
    };
    const auto living = [] {
        Vkm::OpenGLTest::requireContext();
        setShaderSources({scratch(), {}, {}});
        const ComputeShader works = programOf("works", WORKS);
        setShaderSources({scratch() / "other", {}, {}});
        CHECK(shaderSources().root == scratch());
    };
    Vkm::OpenGLTest::requireChildContext();
    REQUIRE(Vkm::Test::inChild(taken) == Vkm::Test::Ended::Returned);
    CHECK(Vkm::Test::inChild(living) == REFUSED);
    CHECK(Vkm::Test::countInLog("shader sources set while a program lives") == 1);
}

TEST("a reload rebuilds only the programs that read the changed file") {
    Vkm::OpenGLTest::requireContext();
    const fs::path shaders = scratch() / "shaders";
    writeText(shaders / "include" / "body.glsl", "void main() {}\n");
    writeText(shaders / "sky" / "compute.shader", "layout(local_size_x = 1) in;\n#include \"body.glsl\"\n");
    setShaderSources({shaders, "include", {}});
    const ComputeShader shader("sky");
    const ComputeShader other = programOf("other", WORKS);
    const uint32_t first = other.id();
    CHECK(reloadChangedShaders(lookAtShaderFiles()) == 0u);

    writeNewer(shaders / "include" / "body.glsl", "void main() { }\n");
    CHECK(reloadChangedShaders(lookAtShaderFiles()) == 1u);
    CHECK(other.id() == first);
}

TEST("a new file that takes the place of a shared include rebuilds the program") {
    Vkm::OpenGLTest::requireContext();
    const fs::path shaders = scratch() / "shaders";
    writeText(shaders / "include" / "body.glsl", "void main() {}\n");
    writeText(shaders / "sky" / "compute.shader", "layout(local_size_x = 1) in;\n#include \"body.glsl\"\n");
    setShaderSources({shaders, "include", {}});
    const ComputeShader shader("sky");
    const ComputeShader other = programOf("other", WORKS);
    CHECK(reloadChangedShaders(lookAtShaderFiles()) == 0u);

    writeNewer(shaders / "sky" / "body.glsl", "void main() { }\n");
    CHECK(reloadChangedShaders(lookAtShaderFiles()) == 1u);
}

TEST("a program with a missing include is rebuilt once the file is written") {
    Vkm::OpenGLTest::requireContext();
    const fs::path shaders = scratch() / "shaders";
    setShaderSources({shaders, "include", {}});
    const ComputeShader shader = programOf("sky", WORKS);
    const ComputeShader other  = programOf("other", WORKS);
    CHECK(reloadChangedShaders(lookAtShaderFiles()) == 0u);

    writeCompute(shaders / "sky", "layout(local_size_x = 1) in;\n#include \"body.glsl\"\n");
    CHECK(reloadChangedShaders(lookAtShaderFiles()) == 0u);
    writeNewer(shaders / "include" / "body.glsl", "void main() {}\n");
    CHECK(reloadChangedShaders(lookAtShaderFiles()) == 1u);
}
