// What runs with no GL context.

#include <cstddef>
#include <cstring>
#include <string>
#include <vector>

#include "vkm_opengl/buffer/buffer.h"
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

TEST("a buffer made by default holds no OpenGL object") {
    const Vkm::OpenGL::Buffer none;
    CHECK(none.id() == 0u);
}

TEST("load() fails and gives the reason when the lookup finds no function") {
    const Vkm::OpenGL::Loaded loaded = Vkm::OpenGL::load(emptyLookup);
    CHECK(!loaded.ok);
    CHECK(loaded.reason.find("no context is current") != std::string::npos);
}

TEST("load() takes every OpenGL function from the lookup that it is given") {
    g_version = "4.5.0 stand-in";
    const Vkm::OpenGL::Loaded loaded = Vkm::OpenGL::load(standInLookup);
    REQUIRE(loaded.ok);
    CHECK(loaded.reason.empty());
    CHECK(reinterpret_cast<GLFunction>(glGetString) == reinterpret_cast<GLFunction>(standInString));
    CHECK(std::strcmp(reinterpret_cast<const char*>(glGetString(GL_VERSION)), "4.5.0 stand-in") == 0);
}

TEST("load() refuses a context older than the library needs and names its version") {
    g_version = "4.3.0 stand-in";
    const Vkm::OpenGL::Loaded loaded = Vkm::OpenGL::load(standInLookup);
    CHECK(!loaded.ok);
    CHECK(
        loaded.reason == "the context is OpenGL 4.3.0 stand-in, older than the 4.5 core this library needs"
    );
}

TEST("load() fails and gives the reason when it is given no lookup") {
    const Vkm::OpenGL::Loaded loaded = Vkm::OpenGL::load(nullptr);
    CHECK(!loaded.ok);
    CHECK(loaded.reason == "load() is given no lookup of OpenGL's functions");
}

TEST("the error check logs each OpenGL error once and stops the program, even if the errors never end") {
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
}

TEST("VKM_OPENGL_CHECK runs its call once, and not at all in a branch that is not taken") {
    REQUIRE(Vkm::OpenGL::load(standInLookup).ok);
    int calls = 0;
    VKM_OPENGL_CHECK(++calls);
    CHECK(calls == 1);
    if (calls == 0) VKM_OPENGL_CHECK(++calls);
    CHECK(calls == 1);
}
