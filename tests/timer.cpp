// A timer ring on a stand-in driver, for what real drivers may not show: a timer that wraps or has no bits, and a span whose stop is not done.

#include <chrono>
#include <cstring>
#include <map>
#include <vector>

#include "vkm_opengl/buffer/gpu_clock.h"
#include "vkm_opengl/buffer/timer_ring.h"
#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/load.h"

#include "stand_in.h"
#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

namespace {

using Vkm::OpenGL::GLFunction;
using Vkm::OpenGL::GpuClock;
using Vkm::OpenGL::TimerRing;
using Vkm::OpenGLTest::standIn;
using Vkm::OpenGLTest::standInLookup;

struct Query {
    GLuint64 stamp  = 0;
    uint64_t issued = 0;  ///< Its number among the stamps issued, from 1.
};

GLint                   g_bits   = 64;  ///< How many the timer has.
GLuint64                g_clock  = 0;   ///< The GPU's time, which a stamp issued now reads.
uint64_t                g_issued = 0;   ///< How many stamps were issued.
uint64_t                g_passed = 0;   ///< How many of them the GPU has passed.
uint64_t                g_waits  = 0;   ///< How many results were asked for before they were done.
std::map<GLuint, Query> g_queries;      ///< Those that exist, by name.
GLuint                  g_named  = 0;   ///< How many names were handed out.

std::chrono::steady_clock::time_point g_cpu;        ///< The CPU's time, which a GpuClock made with cpuNow() reads.
std::chrono::nanoseconds              g_readTakes;  ///< How long a reading of the GPU's time takes the CPU.
std::vector<double>                   g_readAt;     ///< When each reading began, in the CPU's seconds from 0.

std::chrono::steady_clock::time_point cpuNow() {
    return g_cpu;
}

void GLAPIENTRY standInCreateQueries(GLenum, GLsizei count, GLuint* names) {
    for (GLsizei i = 0; i < count; ++i) {
        names[i] = ++g_named;
        g_queries[names[i]] = {};
    }
}
void GLAPIENTRY standInDeleteQueries(GLsizei count, const GLuint* names) {
    for (GLsizei i = 0; i < count; ++i) g_queries.erase(names[i]);
}
void GLAPIENTRY standInQueryCounter(GLuint name, GLenum) {
    g_queries.at(name) = {g_clock, ++g_issued};
}
void GLAPIENTRY standInQueryiv(GLenum, GLenum, GLint* value) {
    *value = g_bits;
}
void GLAPIENTRY standInQueryObjectiv(GLuint name, GLenum, GLint* value) {
    *value = g_queries.at(name).issued <= g_passed ? GL_TRUE : GL_FALSE;
}
// Both clocks move on while the call takes g_readTakes, and the GPU's is read as it ends.
void GLAPIENTRY standInInteger64v(GLenum, GLint64* value) {
    g_readAt.push_back(std::chrono::duration<double>(g_cpu.time_since_epoch()).count());
    g_cpu   += g_readTakes;
    g_clock += static_cast<GLuint64>(g_readTakes.count());
    *value   = static_cast<GLint64>(g_clock);
}
void GLAPIENTRY standInQueryObjectui64v(GLuint name, GLenum, GLuint64* value) {
    const Query& query = g_queries.at(name);
    if (query.issued > g_passed) ++g_waits;
    *value = query.stamp;
}

GLFunction timerLookup(const char* name) {
    if (std::strcmp(name, "glCreateQueries") == 0)       return standIn(standInCreateQueries);
    if (std::strcmp(name, "glDeleteQueries") == 0)       return standIn(standInDeleteQueries);
    if (std::strcmp(name, "glQueryCounter") == 0)        return standIn(standInQueryCounter);
    if (std::strcmp(name, "glGetQueryiv") == 0)          return standIn(standInQueryiv);
    if (std::strcmp(name, "glGetQueryObjectiv") == 0)    return standIn(standInQueryObjectiv);
    if (std::strcmp(name, "glGetQueryObjectui64v") == 0) return standIn(standInQueryObjectui64v);
    if (std::strcmp(name, "glGetInteger64v") == 0)       return standIn(standInInteger64v);
    return standInLookup(name);
}

void loadTimer(GLint bits) {
    g_bits = bits;
    g_cpu       = {};
    g_readTakes = std::chrono::microseconds(2);
    g_readAt.clear();
    REQUIRE(Vkm::OpenGL::load(timerLookup).ok);
}

} // namespace

TEST("a span's time is right when the driver's timer wraps around during it") {
    loadTimer(36);
    TimerRing ring(1);
    g_clock = (GLuint64{1} << 36) - 100;
    ring.start();
    g_clock = 50;
    ring.stop();
    g_passed = g_issued;
    const auto timed = ring.read();
    REQUIRE(timed);
    CHECK(timed->nanoseconds == 150u);
    CHECK(timed->stopped == 50u);
}

TEST("a timer ring does not ask for a span's time before the driver has it") {
    loadTimer(64);
    TimerRing ring(1);
    g_clock = 1000;
    ring.start();
    g_clock = 1700;
    ring.stop();
    g_passed = g_issued - 1;
    CHECK(!ring.read());
    CHECK(g_waits == 0u);
    g_passed = g_issued;
    const auto timed = ring.read();
    REQUIRE(timed);
    CHECK(timed->nanoseconds == 700u);
    CHECK(g_waits == 0u);
}

TEST("a GPU clock places nothing before its first reading, and on a driver without a timer reads and places nothing") {
    loadTimer(64);
    GpuClock clock(cpuNow);
    CHECK(!clock.place(0));
    clock.follow();
    CHECK(clock.place(0));
    loadTimer(0);
    GpuClock none(cpuNow);
    none.follow();
    CHECK(!none.place(0));
    CHECK(g_readAt.empty());
}

TEST("a GPU clock places a time of the GPU's on the CPU's clock within its reading's error, either side of the reading and across the timer's wrap") {
    loadTimer(36);
    // The reading ends 1000 ns before the timer wraps.
    g_clock = (GLuint64{1} << 36) - 1000 - static_cast<GLuint64>(g_readTakes.count());
    GpuClock clock(cpuNow);
    clock.follow();
    const std::chrono::steady_clock::time_point read = g_cpu;
    CHECK(clock.error() == g_readTakes / 2);
    for (const int64_t later : {3000, -500}) {
        const std::optional<std::chrono::steady_clock::time_point> placed = clock.place((g_clock + static_cast<GLuint64>(later)) & ((GLuint64{1} << 36) - 1));
        REQUIRE(placed);
        const std::chrono::steady_clock::duration off = *placed - (read + std::chrono::nanoseconds(later));
        CHECK(off <= clock.error());
        CHECK(-off <= clock.error());
    }
}

TEST("on a driver without a timer, a timer ring says so once and drops every span") {
    loadTimer(0);
    TimerRing ring(1);
    CHECK(g_queries.empty());
    CHECK(Vkm::Test::countInLog("times nothing") == 1);
    for (uint64_t span = 0; span < 2 * TimerRing::FRAMES_HELD; ++span) {
        CHECK(ring.start() == span);
        ring.stop();
        CHECK(ring.dropped() == span + 1);
    }
    g_passed = g_issued;
    CHECK(!ring.read());
    CHECK(g_issued == 0u);
}
