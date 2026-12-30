// What runs with no GL context.

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>

#include "vkm_opengl/core/debug.h"
#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/load.h"
#include "vkm_opengl/detail/error_handle.h"

#include "stand_in.h"
#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

namespace {

using Vkm::OpenGL::GLFunction;
using Vkm::OpenGLTest::g_version;
using Vkm::OpenGLTest::standInLookup;
using Vkm::OpenGLTest::standInString;

GLFunction emptyLookup(const char*) {
    return nullptr;
}

std::vector<GLenum> g_queue;     ///< What the stand-in for GL's error queue answers in turn, and then the last one forever.
size_t              g_read = 0;

GLenum GLAPIENTRY queuedError() {
    return g_queue[std::min(g_read++, g_queue.size() - 1)];
}

} // namespace

TEST("a load() that fails gives the reason") {
    struct Row {
        Vkm::OpenGL::GLLookup lookup;
        const char*           reason;
    };
    const Row rows[] = {
        {nullptr, "load() is given no lookup of OpenGL's functions"},
        {emptyLookup, "no context is current"},
        {standInLookup, "the context is OpenGL 4.3.0 stand-in, older than the 4.5 core this library needs"},
    };
    g_version = "4.3.0 stand-in";
    for (const Row& row : rows) {
        std::printf("  %s\n", row.reason);
        const Vkm::OpenGL::Loaded loaded = Vkm::OpenGL::load(row.lookup);
        CHECK(!loaded.ok);
        CHECK(loaded.reason.find(row.reason) != std::string::npos);
    }
}

TEST("the error check runs its call once, logs each OpenGL error and stops the program") {
    // Runs a check in a child process, on a stand-in for GL's error queue.
    const auto checkOf = [](std::vector<GLenum> queue) {
        return Vkm::Test::inChild([queue] {
            g_queue         = queue;
            glad_glGetError = queuedError;
            Vkm::OpenGL::checkGLError("caller.cpp", 7, "draw");
        });
    };
    const auto said = [](const std::string& code) {
        return Vkm::Test::countInLog("[FATAL] VKM_OPENGL_CHECK failed at caller.cpp:7 in draw: GL error " + code);
    };
    CHECK(checkOf({GL_NO_ERROR}) == Vkm::Test::Ended::Returned);
    CHECK(Vkm::Test::logText().empty());

    const std::vector<GLenum> every = {
        GL_INVALID_ENUM,
        GL_INVALID_VALUE,
        GL_INVALID_OPERATION,
        GL_STACK_OVERFLOW,
        GL_STACK_UNDERFLOW,
        GL_OUT_OF_MEMORY,
        GL_INVALID_FRAMEBUFFER_OPERATION,
        GL_CONTEXT_LOST,
        GL_NO_ERROR,
    };
    CHECK(checkOf(every) == Vkm::Test::Ended::Stopped);
    for (const char* code : {"0x500", "0x501", "0x502", "0x503", "0x504", "0x505", "0x506", "0x507"}) {
        CHECK(said(code) == 1);
    }

    // As on Windows with no context current.
    CHECK(checkOf({GL_INVALID_OPERATION}) == Vkm::Test::Ended::Stopped);
    CHECK(said("0x502") == 2);
    // No GL error.
    CHECK(checkOf({0x1234u}) == Vkm::Test::Ended::Stopped);
    CHECK(said("0x1234") == 1);

    g_queue         = {GL_NO_ERROR};
    glad_glGetError = queuedError;
    int calls = 0;
    VKM_OPENGL_CHECK(++calls);
    if (calls == 0) VKM_OPENGL_CHECK(++calls);
    CHECK(calls == 1);
}

TEST("a program can ask whether the driver ran out of memory, which it answers once, and any other error is logged") {
    g_queue         = {GL_INVALID_VALUE, GL_OUT_OF_MEMORY, GL_NO_ERROR};
    g_read          = 0;
    glad_glGetError = queuedError;
    CHECK(Vkm::OpenGL::ranOutOfMemory());
    CHECK(Vkm::Test::countInLog("[ERROR] An earlier call left GL error 0x501") == 1);
    CHECK(!Vkm::OpenGL::ranOutOfMemory());
    CHECK(Vkm::Test::countInLog("GL error") == 1);
}
