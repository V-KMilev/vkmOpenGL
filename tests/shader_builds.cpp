// Programs built in parallel, on a stand-in driver that compiles for as long as a test needs.

#include <chrono>
#include <cstdint>
#include <cstring>
#include <string>

#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/load.h"
#include "vkm_opengl/shader/compute_shader.h"
#include "vkm_opengl/shader/shader_builds.h"

#include "stand_in.h"
#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

namespace {

using Clock = std::chrono::steady_clock;

using Vkm::OpenGL::ComputeShader;
using Vkm::OpenGL::GLFunction;
using Vkm::OpenGLTest::standIn;

Clock::time_point g_done;       ///< When the driver has compiled what it was given. At once until a test sets it.
int64_t           g_asked = 0;  ///< How many times it was asked whether it has compiled a program.
GLuint            g_named = 0;  ///< How many names were handed out.

GLuint GLAPIENTRY createProgram() {
    return ++g_named;
}
GLuint GLAPIENTRY createShader(GLenum) {
    return ++g_named;
}
void GLAPIENTRY getProgramiv(GLuint, GLenum name, GLint* value) {
    *value = GL_TRUE;
    if (name != GL_COMPLETION_STATUS_KHR) return;
    ++g_asked;
    if (Clock::now() < g_done) *value = GL_FALSE;
}
void GLAPIENTRY getShaderiv(GLuint, GLenum, GLint* value) {
    *value = GL_TRUE;
}
void GLAPIENTRY takeName(GLuint) {}
void GLAPIENTRY attachShader(GLuint, GLuint) {}
void GLAPIENTRY shaderSource(GLuint, GLsizei, const GLchar* const*, const GLint*) {}
void GLAPIENTRY dispatchCompute(GLuint, GLuint, GLuint) {}
void GLAPIENTRY objectLabel(GLenum, GLuint, GLsizei, const GLchar*) {}
void GLAPIENTRY maxCompilerThreads(GLuint) {}

GLFunction buildLookup(const char* name) {
    if (std::strcmp(name, "glCreateProgram") == 0)   return standIn(createProgram);
    if (std::strcmp(name, "glCreateShader") == 0)    return standIn(createShader);
    if (std::strcmp(name, "glGetProgramiv") == 0)    return standIn(getProgramiv);
    if (std::strcmp(name, "glGetShaderiv") == 0)     return standIn(getShaderiv);
    if (std::strcmp(name, "glCompileShader") == 0)   return standIn(takeName);
    if (std::strcmp(name, "glLinkProgram") == 0)     return standIn(takeName);
    if (std::strcmp(name, "glUseProgram") == 0)      return standIn(takeName);
    if (std::strcmp(name, "glDeleteShader") == 0)    return standIn(takeName);
    if (std::strcmp(name, "glDeleteProgram") == 0)   return standIn(takeName);
    if (std::strcmp(name, "glAttachShader") == 0)    return standIn(attachShader);
    if (std::strcmp(name, "glShaderSource") == 0)    return standIn(shaderSource);
    if (std::strcmp(name, "glDispatchCompute") == 0) return standIn(dispatchCompute);
    if (std::strcmp(name, "glObjectLabel") == 0)     return standIn(objectLabel);
    return Vkm::OpenGLTest::standInLookup(name);
}

void loadParallel() {
    REQUIRE(Vkm::OpenGL::load(buildLookup).ok);
    GLAD_GL_KHR_parallel_shader_compile = 1;
    glad_glMaxShaderCompilerThreadsKHR  = maxCompilerThreads;
    REQUIRE(Vkm::OpenGL::compileInParallel());
}

std::string programFolder() {
    const auto folder = Vkm::Test::scratch() / "program";
    Vkm::Test::writeText(folder / "compute.shader", "void main() {}\n");
    return folder.string();
}

} // namespace

TEST("a first use that waits for the driver asks it at most once a millisecond, and says once, after a second, that it waits on") {
    loadParallel();
    const std::string folder = programFolder();
    for (const int compiles : {100, 1200}) {
        const ComputeShader program(folder);
        REQUIRE(Vkm::OpenGL::startNextShader());
        g_asked = 0;
        const Clock::time_point begun = Clock::now();
        g_done = begun + std::chrono::milliseconds(compiles);
        program.dispatch(1);
        const auto waited = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - begun);
        CHECK(Clock::now() >= g_done);
        CHECK(g_asked <= waited.count() + 1);
        CHECK(Vkm::Test::countInLog("The driver has not finished the programs it compiles in a second") == (compiles > 1000 ? 1 : 0));
    }
}
