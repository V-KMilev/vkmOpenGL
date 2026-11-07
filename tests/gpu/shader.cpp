// Programs on a real context: built, checked, their uniforms set, and rebuilt.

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
#include <thread>
#include <utility>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/detail/shader_preprocess.h"
#include "vkm_opengl/shader/compute_shader.h"
#include "vkm_opengl/shader/shader.h"
#include "vkm_opengl/shader/shader_reload.h"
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
)";  ///< A uniform of each type a setter sets, each read, so each is active.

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

size_t countOf(const std::string& text, const std::string& what) {
    size_t count = 0;
    for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + 1)) ++count;
    return count;
}

// A program of one compute stage, and where its error may be named.
struct Stage {
    std::string name;
    std::string text;
    std::string named;  ///< Each form its error may be named in, apart by '|'.
};

// The line at of the file of source number source in NVIDIA's form or in Mesa's.
std::string lineForms(uint32_t at, uint32_t source = 1) {
    const std::string number = std::to_string(at);
    const std::string file   = std::to_string(source);
    return file + "(" + number + ") :|" + file + ":" + number + "(";
}

// Each stage built beside an inc.glsl holding included: the name and error of each whose error names none of its forms.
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

// Each read as GLSL reads it: a declaration a backslash splits, a comment over lines, a `//` holding `/*` and an include, a group, a directive after a comment; tabs and a '~' in code, and in a comment a byte past ASCII, a control byte or DEL.
void addPiece(std::vector<std::string>& lines, std::mt19937& random, uint32_t& declared) {
    const std::string name     = std::to_string(declared++);
    const std::string variable = "float g" + name + " = 1.0;";
    const size_t split = 1 + random() % (variable.size() - 1);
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

TEST("a stage that does not compile throws with the driver's log, and logs nothing") {
    Vkm::OpenGLTest::requireContext();
    const fs::path folder = scratch() / "shaders" / "broken";
    writeCompute(folder, BROKEN);
    const std::string why  = thrownBy([&folder] { ComputeShader shader(folder.string()); });
    const std::string said = "Shader 'broken' failed to compile its compute stage: ";
    CHECK(why.rfind(said, 0) == 0u);
    CHECK(why.size() > said.size());
    CHECK(Vkm::Test::logText().empty());
}

TEST("a stage that does not compile in an include has its error's line numbered as in the include, and says which file each number is") {
    Vkm::OpenGLTest::requireContext();
    const fs::path folder = scratch() / "shaders" / "included";
    writeText(folder / "broken.glsl", "float fine() { return 1.0; }\nfloat broken() { return missing; }\n");
    writeCompute(folder, "#include \"broken.glsl\"\nlayout(local_size_x = 1) in;\nvoid main() {}\n");
    const std::string why = thrownBy([&folder] { ComputeShader shader(folder.string()); });
    const auto has = [&why](const std::string& text) { return why.find(text) != std::string::npos; };
    // NVIDIA writes a line as 2(2), Mesa as 2:2(column).
    const bool lineNamed = has("2(2)") || has("2:2(");
    CHECK(lineNamed);
    const std::string stage   = fs::canonical(folder / "compute.shader").string();
    const std::string include = fs::canonical(folder / "broken.glsl").string();
    const std::string files   = "1 '" + stage + "', 2 '" + include + "'";
    CHECK(has("Its files by number: 0 the version, the prelude and the defines, " + files));
}

TEST("a stage whose include gains an #error no longer builds, a comment in the stage holding an #include or not, even where the driver's shader cache holds the build before") {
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

TEST("a stage of CR LF lines that a backslash continues has its error's line past the continuation numbered as in its file") {
    Vkm::OpenGLTest::requireContext();
    const fs::path    folder = scratch() / "shaders" / "crlf";
    const std::string twice  = "#define TWICE(x) \\\r\n    ((x) * 2.0)\r\n";
    writeCompute(folder, twice + "layout(local_size_x = 1) in;\r\nvoid main() { float x = missing; }\r\n");
    const std::string why = thrownBy([&folder] { ComputeShader shader(folder.string()); });
    // NVIDIA writes a line as 1(4), Mesa as 1:4(column).
    const bool lineNamed = why.find("1(4)") != std::string::npos || why.find("1:4(") != std::string::npos;
    CHECK(lineNamed);
}

TEST("a stage whose groups the drivers read apart has its error's line numbered as in its file and compiles once a file it includes twice, in such a group or not, and one whose comment they would read apart is refused at its line") {
    Vkm::OpenGLTest::requireContext();
    const std::string body = "layout(local_size_x = 1) in;\nvoid main() {}\n";
    // In a group it skips, Mesa reads a directive mid-line or after a name it begins (#ifndefDEBUG), and NVIDIA neither, so NVIDIA takes the include Mesa skips.
    const std::string inc     = "#include \"inc.glsl\"\n";
    const std::string undef   = "#ifdef UNDEF\n";
    const std::string midline = undef + "x #ifdef Y\n#endif\n" + inc + undef + "x #endif\n#endif\n";
    const std::string prefix  = "#if 0\n#ifndefDEBUG\n#endif\n" + inc + "#if 0\n#endifX\n#endif\n";
    // In a group it skips, NVIDIA opens no comment after code: the preprocessor refuses one left open, and one begun alone on its line both drivers read.
    const std::string after = "#ifdef LEGACY\nfloat legacy(); /* was:\n#ifdef FAST\n */\n#endif\n";
    const std::string alone = "#ifdef LEGACY\n/* was:\n#ifdef FAST\n */\n#endif\n" + inc;
    const std::string error = "float e = missing;\n";
    const std::string typo  = "#ifdefUNDEF\n" + inc + "#endif\nvoid main() { int a = ; }\n";
    const std::vector<Stage> stages = {
        // NVIDIA refuses #ifdefUNDEF at its line, and Mesa reads #ifdef UNDEF.
        {"typo", typo, lineForms(1) + "|" + lineForms(4)},
        {"prefix", prefix + error + body, lineForms(8)},
        {"midline", midline + error + body, lineForms(8)},
        {"after", after + inc + error + body, "compute.shader', line 2: "},
        {"alone", alone + error + body, lineForms(7)},
    };
    CHECK(misnamed(stages, "const int INC = 1;\n") == "");
    // A later include of a file compiles it once, where a group held it before or not: each driver keeps the copy it takes first.
    for (const std::string& before : {midline, inc}) {
        const fs::path twice = scratch() / "shaders" / "twice";
        writeText(twice / "inc.glsl", "const int INC = 1;\n");
        writeCompute(twice, before + inc + "const int b = INC;\n" + body);
        CHECK(thrownBy([&twice] { ComputeShader shader(twice.string()); }).empty());
    }
}

TEST("a stage whose error is on a line ending a group the compile skips, before its first include, has its error's line numbered as in its file") {
    Vkm::OpenGLTest::requireContext();
    const std::string body    = "#include \"inc.glsl\"\nlayout(local_size_x = 1) in;\nvoid main() {}\n";
    const std::string skipped = "#ifdef NONE\nint b;\n";
    const std::vector<Stage> stages = {
        {"else", skipped + "#else x\n#endif\n" + body, lineForms(3)},
        {"endif", skipped + "#endif x\n" + body, lineForms(3)},
    };
    CHECK(misnamed(stages, "const int INC = 1;\n") == "");
}

TEST("a file whose one fault is a stray #else, #elif or #endif or a group left open stops the compile at an include that holds it, included in no group, or, for a stray #endif, in a skipped group opened in text the compile takes") {
    Vkm::OpenGLTest::requireContext();
    const std::string body = "layout(local_size_x = 1) in;\nvoid main() {}\n";
    const std::string inc  = "#include \"inc.glsl\"\n";
    const std::string used = "int x;\n" + inc + body;
    // Its guard's group gone on with: the rest of the first copy would be dropped without a word, and a later copy would compile its first part again.
    const std::string stray = "float a;\n#else\nfloat b;\n";
    CHECK(misnamed({{"else", used, lineForms(2)}, {"twice", inc + inc + body, lineForms(1)}}, stray) == "");
    CHECK(misnamed({{"elif", used, lineForms(2)}}, "float a;\n#elif 1\nfloat b;\n") == "");
    const std::string ends = "float a;\n#endif\nfloat b;\n";
    CHECK(misnamed({{"endif", used, lineForms(2)}}, ends) == "");
    // A group left open, whether the compile skips its body or takes it, or one its includer left open for it to close.
    const std::string opened = "#ifndef NONE\nfloat a;\n";
    CHECK(misnamed({{"open", used, lineForms(2)}}, "#ifdef NONE\nfloat a;\n") == "");
    CHECK(misnamed({{"taken", used, lineForms(2)}}, opened) == "");
    CHECK(misnamed({{"closes", "int x;\n#ifdef NONE\n" + inc + body, lineForms(3)}}, ends) == "");
    // Nested, a stray #else is named in the file whose include it is; a stray #endif, or a group left open that the compile takes, at the stage's include that holds it.
    const std::string nested = "#include \"mid.glsl\"\n" + body;
    for (const char* name : {"nested", "nestedEnds", "nestedOpened"}) {
        writeText(scratch() / "shaders" / name / "mid.glsl", "int y;\n" + inc);
    }
    CHECK(misnamed({{"nested", nested, lineForms(2, 2)}}, stray) == "");
    CHECK(misnamed({{"nestedEnds", nested, lineForms(1)}}, ends) == "");
    CHECK(misnamed({{"nestedOpened", nested, lineForms(1)}}, opened) == "");
}

TEST("a generated stage has its error's line numbered as in its file, and what the preprocessor refuses named at its file and line") {
    Vkm::OpenGLTest::requireContext();
    const std::vector<std::string> names   = {"compute.shader", "a.glsl", "b.glsl"};
    const std::vector<std::string> rests   = {"", " // a", " /* a */"};
    const std::vector<std::string> outside = {"float s\xC3\xA9;", "#pragma \"q\"", "// r\rfloat s;"};
    // Where an include stands: in no group, in one the compile skips or takes, or in one each driver reads its own way.
    using Group = std::pair<std::vector<std::string>, std::vector<std::string>>;
    const std::vector<Group> groups = {
        {{}, {}},
        {{"#ifdef NONE"}, {"#endif"}},
        {{"#ifndef NONE"}, {"#endif"}},
        {{"#if 0", "float h;", "#else"}, {"#endif"}},
        {{"#ifdef NONE", "x #ifdef Y", "#endif"}, {"#ifdef NONE", "x #endif", "#endif"}},
        {{"#if 0", "#ifndefDEBUG", "#endif"}, {"#if 0", "#endifX", "#endif"}},
    };
    std::mt19937 random(11);  // fixed: each run makes the same stages
    uint32_t declared = 0;
    for (uint32_t stage = 0; stage < 100; ++stage) {
        // The stage includes a.glsl, which may include b.glsl: files 1 to 3. One holds the fault: below 6 an error (5 in the stage before its first include on a line ending a group the compile skips), 6 a comment begun after code left open, 7 code after an include, 8 a byte past ASCII or a quote outside a comment or a lone CR in one, 9 a comment the file ends inside.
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
                // Each file but the last includes the next once in no group, so an error in it compiles, and may again in a group; any may include one being read.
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
                    // Only in the stage, whose text no include copies again, before its first include.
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
            // Some files of CR LF lines, some opened by a byte order mark.
            const std::string end = random() % 10 < 3 ? "\r\n" : "\n";
            std::string text = random() % 10 == 0 ? "\xEF\xBB\xBF" : "";
            for (const std::string& written : lines) text += written + end;
            writeText(folder / names[file], text);
        }
        const std::string why    = thrownBy([&folder] { ComputeShader shader(folder.string()); });
        const std::string number = std::to_string(faulty + 1);
        const std::string at     = std::to_string(line);
        const auto has = [&why](const std::string& text) { return why.find(text) != std::string::npos; };
        // NVIDIA writes a line as 1(5) : error, Mesa as 1:5(column): error or preprocessor error, the preprocessor as 'file', line 5; the one error the stage holds.
        const size_t errors = countOf(why, ": error") + countOf(why, "preprocessor error");
        const bool named    = fault < 6
            ? (has(number + "(" + at + ") :") || has(number + ":" + at + "(")) && errors == 1
            : has(names[faulty] + "', line " + at + ": ");
        const std::string stageAt = folder.filename().string() + ", file " + number + " line " + at;
        CHECK((named ? "" : stageAt + ": " + why) == "");
    }
}

TEST("a program that does not link throws with the driver's log and which file each number is, and logs nothing") {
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

TEST("a program's label and its failures name its folder, given with a trailing slash or without") {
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

TEST("compiled in parallel, a program is checked once the driver is done with it, one a call, and a failed one throws then") {
    Vkm::OpenGLTest::requireContext();
    if (!ShaderBase::compileInParallel()) Vkm::Test::skip("the driver compiles nothing in parallel");
    const ComputeShader works  = programOf("works", WORKS);
    const ComputeShader broken = programOf("broken", BROKEN);
    CHECK(countShaders().live == 2u);
    CHECK(countShaders().unchecked == 2u);

    // The driver finishes them on a thread of its own, and nothing checks them meanwhile; one that never does is the suite's time limit's to end.
    while (countShaders().compiling > 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    CHECK(countShaders().unchecked == 2u);

    CHECK(checkNextShader());
    CHECK(countShaders().unchecked == 1u);
    const std::string why = thrownBy([] { checkNextShader(); });
    CHECK(why.rfind("Shader 'broken' failed to compile its compute stage: ", 0) == 0u);
    CHECK(countShaders().unchecked == 0u);
    CHECK(!checkNextShader());
}

TEST("a context loaded after one that compiled in parallel checks each program as it is built") {
    Vkm::OpenGLTest::requireContext();
    if (!ShaderBase::compileInParallel()) Vkm::Test::skip("the driver compiles nothing in parallel");
    Vkm::OpenGLTest::requireNewContext();
    const std::string why = thrownBy([] { programOf("broken", BROKEN); });
    CHECK(why.rfind("Shader 'broken' failed to compile its compute stage: ", 0) == 0u);
    const ComputeShader works = programOf("works", WORKS);
    CHECK(countShaders().unchecked == 0u);
}

TEST("each uniform setter sets its uniform on the program, bound or not") {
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

TEST("a uniform set to a new value takes it, and one set to the value it was last given goes no further") {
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

    // Behind the library's back, as nothing else may: a set of what it last set does not reach GL.
    glProgramUniform1f(shader.id(), glGetUniformLocation(shader.id(), "f"), 9.0f);
    shader.setUniform1f("f", 2.0f);
    CHECK(floatsOf(shader, "f", 1) == std::vector<float>{9.0f});
}

TEST("a folder that holds a geometry stage builds it into the program, between the vertex and fragment stages") {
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

TEST("after a reload, a setter sends its value to the new program, though the old one held it") {
    Vkm::OpenGLTest::requireContext();
    const fs::path shaders = scratch() / "shaders";
    setShaderSources({shaders, {}, {}});
    ComputeShader shader = programOf("uniforms", UNIFORMS);
    CHECK(reloadChangedShaders() == 0u);
    shader.setUniform1f("f", 5.0f);

    writeCompute(shaders / "uniforms", UNIFORMS);
    REQUIRE(reloadChangedShaders() == 1u);
    CHECK(floatsOf(shader, "f", 1) == std::vector<float>{0.0f});
    shader.setUniform1f("f", 5.0f);
    CHECK(floatsOf(shader, "f", 1) == std::vector<float>{5.0f});
}

TEST("hasUniform answers whether a program has a uniform, saying nothing, and a setter of one it lacks warns once") {
    Vkm::OpenGLTest::requireContext();
    ComputeShader shader = programOf("uniforms", UNIFORMS);
    CHECK(shader.hasUniform("f"));
    CHECK(!shader.hasUniform("absent"));
    CHECK(Vkm::Test::logText().empty());

    shader.setUniform1f("missing", 1.0f);
    shader.setUniform1f("missing", 2.0f);
    CHECK(Vkm::Test::countInLog("uniform 'missing' does not exist") == 1);
}

TEST("a uniform asked for by null stops the program with the library's asserts on, and with them off it is logged and not had") {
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

TEST("a program made with no context current stops the program with the library's asserts on, and with them off it is logged, throws nothing and holds none, which no later call uses") {
    Vkm::OpenGLTest::requireChildContext();
    const Vkm::Test::Ended ended = Vkm::Test::inChild([] {
        Vkm::OpenGLTest::requireContext();
        const fs::path folder = scratch() / "shaders" / "none";
        writeCompute(folder, UNIFORMS);
        const fs::path drawnFolder = scratch() / "shaders" / "drawn";
        writeText(drawnFolder / "vertex.shader", "void main() { gl_Position = vec4(0.0); }\n");
        writeText(drawnFolder / "fragment.shader", "out vec4 color;\nvoid main() { color = vec4(1.0); }\n");
        writeCompute(scratch() / "shaders" / "bound", WORKS);
        // Bound by the library, so binding no program in its place would reach GL.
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
    // With the asserts on, the child stops at the first refusal, before any call.
    const int calls = Vkm::Log::ASSERTS ? 0 : 1;
    CHECK(Vkm::Test::countInLog("dispatch on a program holding no name") == calls);
    CHECK(Vkm::Test::countInLog("uniformLocation on a program holding no name") == 2 * calls);
    CHECK(Vkm::Test::countInLog("bind on a program holding no name") == calls);
}

TEST("a reload that no longer compiles keeps the program, says so once, and the next that does takes over") {
    Vkm::OpenGLTest::requireContext();
    const fs::path shaders = scratch() / "shaders";
    writeCompute(shaders / "reloaded", WORKS);
    setShaderSources({shaders, {}, {}});
    const ComputeShader shader("reloaded");
    const uint32_t first = shader.id();
    CHECK(reloadChangedShaders() == 0u);

    writeCompute(shaders / "reloaded", BROKEN);
    CHECK(reloadChangedShaders() == 0u);
    CHECK(shader.id() == first);
    CHECK(Vkm::Test::countInLog("keeping the previous program") == 1);
    shader.dispatch(1);

    writeCompute(shaders / "reloaded", WORKS);
    CHECK(reloadChangedShaders() == 1u);
    CHECK(shader.id() != first);
    shader.dispatch(1);
    CHECK(glIsProgram(first) == GL_FALSE);
}

TEST("sources set while a program lives stop the program with the library's asserts on, saying why, and with them off they are logged and nothing is set, while set before the first or once every one is gone they are taken") {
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

TEST("a reload rebuilds only the programs that read the file written, an include in the include folder too") {
    Vkm::OpenGLTest::requireContext();
    const fs::path shaders = scratch() / "shaders";
    writeText(shaders / "include" / "body.glsl", "void main() {}\n");
    writeText(shaders / "sky" / "compute.shader", "layout(local_size_x = 1) in;\n#include \"body.glsl\"\n");
    setShaderSources({shaders, "include", {}});
    const ComputeShader shader("sky");
    const ComputeShader other = programOf("other", WORKS);
    const uint32_t first = other.id();
    CHECK(reloadChangedShaders() == 0u);

    writeNewer(shaders / "include" / "body.glsl", "void main() { }\n");
    CHECK(reloadChangedShaders() == 1u);
    CHECK(other.id() == first);
}

TEST("a file added beside a program's stages rebuilds it, as an include read before the include folder's") {
    Vkm::OpenGLTest::requireContext();
    const fs::path shaders = scratch() / "shaders";
    writeText(shaders / "include" / "body.glsl", "void main() {}\n");
    writeText(shaders / "sky" / "compute.shader", "layout(local_size_x = 1) in;\n#include \"body.glsl\"\n");
    setShaderSources({shaders, "include", {}});
    const ComputeShader shader("sky");
    const ComputeShader other = programOf("other", WORKS);
    CHECK(reloadChangedShaders() == 0u);

    writeNewer(shaders / "sky" / "body.glsl", "void main() { }\n");
    CHECK(reloadChangedShaders() == 1u);
}

TEST("a program whose reload found an include missing is rebuilt once the include is written") {
    Vkm::OpenGLTest::requireContext();
    const fs::path shaders = scratch() / "shaders";
    setShaderSources({shaders, "include", {}});
    const ComputeShader shader = programOf("sky", WORKS);
    const ComputeShader other  = programOf("other", WORKS);
    CHECK(reloadChangedShaders() == 0u);

    writeCompute(shaders / "sky", "layout(local_size_x = 1) in;\n#include \"body.glsl\"\n");
    CHECK(reloadChangedShaders() == 0u);
    writeNewer(shaders / "include" / "body.glsl", "void main() {}\n");
    CHECK(reloadChangedShaders() == 1u);
}
