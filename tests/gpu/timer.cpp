// TimerRing on a real driver.

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <optional>

#include "vkm_opengl/buffer/fence.h"
#include "vkm_opengl/buffer/gpu_clock.h"
#include "vkm_opengl/buffer/stream_ring.h"
#include "vkm_opengl/buffer/timer_ring.h"
#include "vkm_opengl/core/gl.h"

#include "gpu/context.h"
#include "gpu/late.h"
#include "refused.h"
#include "vkm_test/check.h"

using namespace Vkm::OpenGL;
using Vkm::OpenGLTest::LateDraw;
using Vkm::OpenGLTest::REFUSED;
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

TEST("a span around a draw is longer than an empty one and no longer than the CPU measured") {
    LateDraw draw;
    requireTimer();
    untilLate([&](int steps) {
        TimerRing ring(1);
        const uint64_t drawn = ring.slots() - 1;
        for (uint64_t span = 0; span < drawn; ++span) {
            ring.start();
            ring.stop();
        }
        const Clock::time_point from = Clock::now();
        CHECK(ring.start() == drawn);
        draw.run(steps);
        ring.stop();
        glFinish();
        const uint64_t seen = nanosecondsSince(from);

        uint64_t empty = UINT64_MAX;
        for (uint64_t span = 0; span < drawn; ++span) {
            const std::optional<TimerRing::Timed> timed = ring.read();
            REQUIRE(timed);
            CHECK(timed->span == span);
            empty = std::min(empty, timed->nanoseconds);
        }
        const std::optional<TimerRing::Timed> timed = ring.read();
        REQUIRE(timed);
        CHECK(timed->span == drawn);
        CHECK(timed->nanoseconds <= seen);
        return empty < timed->nanoseconds;
    });
}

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

TEST("a timer ring reads finished spans in order, each once and without waiting") {
    LateDraw draw;
    requireTimer();
    untilLate([&](int steps) {
        TimerRing ring(3);
        const uint64_t first = ring.start();
        draw.run(steps);
        ring.stop();
        Fence drawn;
        drawn.place();
        const uint64_t second = ring.start();
        ring.stop();
        const uint64_t third = ring.start();
        const bool early = ring.read() || ring.read();
        // A read that waits for the draw finds it done every time.
        if (drawn.passed()) return false;
        CHECK(!early);

        glFinish();
        CHECK(readsNext(ring, first));
        CHECK(readsNext(ring, second));
        CHECK(!ring.read());
        ring.stop();
        glFinish();
        CHECK(readsNext(ring, third));
        CHECK(!ring.read());
        CHECK(ring.dropped() == 0u);
        return true;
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

TEST("a host that reads every finished span in each frame loses none, even when the GPU is far behind") {
    LateDraw draw;
    requireTimer();
    untilLate([&](int steps) {
        StreamRing stream;
        TimerRing  ring(1);
        uint64_t   next = 0;
        std::array<Fence, StreamRing::FRAMES_IN_FLIGHT> drawn;
        for (uint32_t frame = 0; frame < 3 * TimerRing::FRAMES_HELD; ++frame) {
            // The GPU is as far behind as the stream allows while the write below waits for this draw.
            Fence& oldest = drawn[frame % StreamRing::FRAMES_IN_FLIGHT];
            if (frame >= StreamRing::FRAMES_IN_FLIGHT && oldest.passed()) return false;
            const uint8_t byte = 1;
            stream.write(&byte, 1);
            ring.start();
            draw.run(steps);
            ring.stop();
            oldest.place();
            stream.endFrame();
            while (const std::optional<TimerRing::Timed> timed = ring.read()) CHECK(timed->span == next++);
        }
        CHECK(ring.dropped() == 0u);
        glFinish();
        while (ring.read()) ++next;
        CHECK(next == 3u * TimerRing::FRAMES_HELD);
        return true;
    });
}

TEST("a timer ring refuses a start inside a span and a stop outside one") {
    const auto twice = [](bool start) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            TimerRing ring(1);
            const uint64_t open = ring.start();
            if (start) CHECK(ring.start() == open);
            ring.stop();
            if (!start) ring.stop();
            if (ring.slots() == 0) return;
            glFinish();
            CHECK(readsNext(ring, open));
            CHECK(!ring.read());
            CHECK(ring.dropped() == 0u);
        });
    };
    Vkm::OpenGLTest::requireChildContext();
    CHECK(twice(true) == REFUSED);
    CHECK(twice(false) == REFUSED);
    CHECK(Vkm::Test::countInLog("a span started while another is open") == 1);
    CHECK(Vkm::Test::countInLog("a span stopped with none open") == 1);
}

TEST("a timer ring of a wrong size or without a context is refused and drops every span") {
    const auto make = [](uint32_t spansPerFrame, bool current) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            if (!current) Vkm::OpenGLTest::dropContext();
            TimerRing ring(spansPerFrame);
            CHECK(ring.start() == 0u);
            ring.stop();
            CHECK(ring.start() == 1u);
            ring.stop();
            CHECK(ring.dropped() == 2u);
            if (current) glFinish();
            CHECK(!ring.read());
        });
    };
    Vkm::OpenGLTest::requireChildContext();
    CHECK(make(0, true) == REFUSED);
    CHECK(make(TimerRing::MOST_SPANS_PER_FRAME + 1, true) == REFUSED);
    CHECK(make(1, false) == REFUSED);
    CHECK(Vkm::Test::countInLog("a timer ring made for 0 spans a frame") == 1);
    CHECK(Vkm::Test::countInLog("a timer ring made for 268435456 spans a frame") == 1);
    CHECK(Vkm::Test::countInLog("a timer ring handed no names") == 1);
}
