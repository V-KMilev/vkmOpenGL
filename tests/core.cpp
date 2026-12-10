// What runs with no GL context: an object made by default, and load() through a lookup of the test's own or none.

#include <cstddef>
#include <cstring>
#include <string>
#include <vector>

#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/load.h"
#include "vkm_opengl/detail/error_handle.h"

#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

namespace {

using Vkm::OpenGL::GLFunction;

const char* g_version = "";  ///< What the stand-in glGetString answers for GL_VERSION.

// Stand-ins for the calls load() makes, each of GL's own type: a driver with no extension, at g_version.
const GLubyte* GLAPIENTRY standInString(GLenum name) {
    return reinterpret_cast<const GLubyte*>(name == GL_VERSION ? g_version : "");
}
const GLubyte* GLAPIENTRY standInStringi(GLenum, GLuint) {
    return reinterpret_cast<const GLubyte*>("");
}
void GLAPIENTRY standInIntegerv(GLenum name, GLint* value) {
    *value = name == GL_MAX_LABEL_LENGTH ? 256 : 0;
}
GLenum GLAPIENTRY standInError() {
    return GL_NO_ERROR;
}
void GLAPIENTRY standInPixelStore(GLenum, GLint) {}

GLFunction standInLookup(const char* name) {
    const auto as = [](auto function) { return reinterpret_cast<GLFunction>(function); };
    if (std::strcmp(name, "glGetString") == 0)   return as(standInString);
    if (std::strcmp(name, "glGetStringi") == 0)  return as(standInStringi);
    if (std::strcmp(name, "glGetIntegerv") == 0) return as(standInIntegerv);
    if (std::strcmp(name, "glGetError") == 0)    return as(standInError);
    if (std::strcmp(name, "glPixelStorei") == 0) return as(standInPixelStore);
    return nullptr;
}

GLFunction emptyLookup(const char*) {
    return nullptr;
}

std::vector<GLenum> g_queue;     ///< What the stand-in queue answers, in turn; its last forever after.
size_t              g_read = 0;  ///< How many it has answered.

GLenum GLAPIENTRY queuedError() {
    return g_queue[std::min(g_read++, g_queue.size() - 1)];
}

} // namespace

TEST("an object made by default holds no name") {
    const Vkm::OpenGL::Buffer none;
    CHECK(none.id() == 0u);
}

TEST("load through a lookup that finds nothing answers no, says why, and throws nothing") {
    const Vkm::OpenGL::Loaded loaded = Vkm::OpenGL::load(emptyLookup);
    CHECK(!loaded.ok);
    CHECK(loaded.reason.find("no context is current") != std::string::npos);
}

TEST("load takes every function from the lookup it is given, and a consumer calls them by GL's names") {
    g_version = "4.5.0 stand-in";
    const Vkm::OpenGL::Loaded loaded = Vkm::OpenGL::load(standInLookup);
    REQUIRE(loaded.ok);
    CHECK(loaded.reason.empty());
    CHECK(reinterpret_cast<GLFunction>(glGetString) == reinterpret_cast<GLFunction>(standInString));
    CHECK(std::strcmp(reinterpret_cast<const char*>(glGetString(GL_VERSION)), "4.5.0 stand-in") == 0);
}

TEST("load of a context older than the version the library needs answers no, naming the context's") {
    g_version = "4.3.0 stand-in";
    const Vkm::OpenGL::Loaded loaded = Vkm::OpenGL::load(standInLookup);
    CHECK(!loaded.ok);
    CHECK(
        loaded.reason == "the context is OpenGL 4.3.0 stand-in, older than the 4.5 core this library needs"
    );
}

TEST("load given no lookup answers no, saying so") {
    const Vkm::OpenGL::Loaded loaded = Vkm::OpenGL::load(nullptr);
    CHECK(!loaded.ok);
    CHECK(loaded.reason == "load() is given no lookup of OpenGL's functions");
}

TEST("a check logs each error GL queued once and stops the program, and a queue that never empties, answering a code again or one GL names no error, ends the reading") {
    // In a child, through a stand-in for GL's queue that answers each of queue in turn, then its last forever.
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

    // Each of GL's eight codes, then none.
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

    // As with no context current on Windows: one code forever, logged once more.
    CHECK(checkOf({GL_INVALID_OPERATION}) == Vkm::Test::Ended::Stopped);
    CHECK(said("0x502") == 2);
    // A value GL names no error, forever: logged once.
    CHECK(checkOf({0x1234u}) == Vkm::Test::Ended::Stopped);
    CHECK(said("0x1234") == 1);
}
