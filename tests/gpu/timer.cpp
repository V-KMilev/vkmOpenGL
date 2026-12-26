// TimerRing on a real driver.

#include <chrono>
#include <cstdint>
#include <optional>

#include "vkm_opengl/buffer/fence.h"
#include "vkm_opengl/buffer/gpu_clock.h"
#include "vkm_opengl/buffer/timer_ring.h"
#include "vkm_opengl/core/gl.h"

#include "gpu/context.h"
#include "gpu/late.h"
#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

using namespace Vkm::OpenGL;
using Vkm::OpenGLTest::LateDraw;
using Vkm::OpenGLTest::untilLate;

namespace {

using Clock = std::chrono::steady_clock;

uint64_t nanosecondsSince(Clock::time_point from) {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - from).count());
}

bool readsNext(TimerRing& ring, uint64_t span) {
    const std::optional<TimerRing::Timed> timed = ring.read();
    return timed && timed->span == span;
}

void requireTimer() {
    if (TimerRing(1).slots() == 0) Vkm::Test::skip("the driver's timestamps have no bits");
}

} // namespace

TEST("a GPU clock places a span's stop after the CPU began the span and before the GPU was known to have finished it") {
    LateDraw draw;
    requireTimer();
    GpuClock clock;
    clock.follow();
    TimerRing ring(1);
    const Clock::time_point from = Clock::now();
    ring.start();
    draw.run(1);
    ring.stop();
    glFinish();
    const Clock::time_point to = Clock::now();
    const std::optional<TimerRing::Timed> timed = ring.read();
    REQUIRE(timed);
    const std::optional<Clock::time_point> placed = clock.place(timed->stopped);
    REQUIRE(placed);
    CHECK(*placed >= from - clock.error());
    CHECK(*placed <= to + clock.error());
}

TEST("a timer ring reads each finished span once, in order, with the time that the GPU took for it") {
    LateDraw draw;
    requireTimer();
    untilLate([&](int steps) {
        TimerRing ring(3);
        const Clock::time_point from = Clock::now();
        const uint64_t drawn = ring.start();
        draw.run(steps);
        ring.stop();
        Fence done;
        done.place();
        const uint64_t empty = ring.start();
        ring.stop();
        const uint64_t open = ring.start();
        const bool early    = ring.read() || ring.read();
        // A read that waits for the draw finds it done every time.
        if (done.passed()) return false;
        CHECK(!early);

        glFinish();
        const uint64_t seen = nanosecondsSince(from);
        const std::optional<TimerRing::Timed> first  = ring.read();
        const std::optional<TimerRing::Timed> second = ring.read();
        REQUIRE(first);
        REQUIRE(second);
        CHECK(first->span == drawn);
        CHECK(second->span == empty);
        CHECK(first->nanoseconds <= seen);
        CHECK(!ring.read());
        ring.stop();
        glFinish();
        CHECK(readsNext(ring, open));
        CHECK(!ring.read());
        CHECK(ring.dropped() == 0u);
        // An empty span may take as long as a draw of few steps.
        return second->nanoseconds < first->nanoseconds;
    });
}

TEST("a span that is not read in time is dropped and counted") {
    LateDraw draw;
    requireTimer();
    untilLate([&](int steps) {
        TimerRing ring(1);
        const uint64_t lost = ring.start();
        draw.run(steps);
        ring.stop();
        Fence drawn;
        drawn.place();
        // The last of these takes the first span's slot.
        for (uint32_t span = 0; span < TimerRing::FRAMES_HELD; ++span) {
            ring.start();
            ring.stop();
        }
        CHECK(ring.dropped() == 1u);
        // A start that waits for the draw finds it done every time.
        if (drawn.passed()) return false;

        glFinish();
        for (uint64_t span = lost + 1; span <= lost + TimerRing::FRAMES_HELD; ++span) CHECK(readsNext(ring, span));
        CHECK(!ring.read());

        // The slots are used twice without a read, so the first round is dropped.
        for (uint32_t span = 0; span < 2 * TimerRing::FRAMES_HELD; ++span) {
            ring.start();
            ring.stop();
        }
        CHECK(ring.dropped() == 1u + TimerRing::FRAMES_HELD);
        glFinish();
        const uint64_t kept = lost + 1 + 2 * TimerRing::FRAMES_HELD;
        for (uint64_t span = kept; span < kept + TimerRing::FRAMES_HELD; ++span) CHECK(readsNext(ring, span));
        CHECK(!ring.read());
        return true;
    });
}
