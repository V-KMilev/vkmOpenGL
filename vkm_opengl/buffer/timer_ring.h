#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "vkm_opengl/buffer/stream_ring.h"
#include "vkm_opengl/core/gl.h"

namespace Vkm::OpenGL {

/**
 * @brief Times how long the GPU takes for spans of commands, and answers a few frames later without waiting.
 *
 * A span is everything issued from a start() to its stop(). Only one can be open at a time. When a later span takes the slot of one that was not read, that one is dropped.
 *
 * On a driver whose timer has no bits, the ring logs that once and times nothing: every span is dropped as it starts.
 */
class TimerRing {
    public:
        static constexpr uint32_t FRAMES_HELD          = StreamRing::FRAMES_IN_FLIGHT + 1;  ///< Frames of spans the ring holds: those a StreamRing keeps in flight, and the one being started. No span is lost when each frame writes to a StreamRing, starts no more spans than the ring was made for, and calls read() until it answers none.
        static constexpr uint32_t MOST_SPANS_PER_FRAME = INT32_MAX / (2 * FRAMES_HELD);     ///< GL counts the queries in a GLsizei.

        /// The time one span took.
        struct Timed {
            uint64_t span        = 0;  ///< As start() returned it.
            uint64_t nanoseconds = 0;  ///< From the span's start to its stop, on the GPU.
            uint64_t stopped     = 0;  ///< The GPU's time at the stop, in nanoseconds of its timer, which a GpuClock places on the CPU's clock.
        };

        /**
         * @brief Make a ring with room for FRAMES_HELD frames of @p spansPerFrame spans.
         *
         * @param spansPerFrame The most spans a frame starts, 1 to MOST_SPANS_PER_FRAME. With the library's asserts off, any other count makes a ring that times nothing.
         */
        explicit TimerRing(uint32_t spansPerFrame);
        ~TimerRing();

        TimerRing(const TimerRing& other) = delete;
        TimerRing& operator=(const TimerRing& other) = delete;

        TimerRing(TimerRing && other) = delete;
        TimerRing& operator=(TimerRing && other) = delete;

        /**
         * @brief Start a span, at the time the GPU has done the commands issued so far.
         *
         * No other may be open.
         *
         * @return The span's number, counted from 0. With the library's asserts off, a call while a span is open starts nothing and returns the open span's number.
         */
        uint64_t start();

        /// Stop the open span, at the time the GPU has done the commands issued so far.
        void stop();

        /**
         * @brief Read the oldest span that is stopped and not yet read.
         *
         * It does not wait for the GPU.
         *
         * Spans come once each, in the order they started. A number that is skipped belongs to a dropped span.
         *
         * @return The span's time. None while the GPU has not passed its stop, and when no stopped span is left. A caller that keeps asking gets it in the end, with no flush of its own.
         */
        std::optional<Timed> read();

        /**
         * @brief Spans that were never read because a later one took their slot.
         *
         * On a ring that times nothing, every span started.
         */
        uint64_t dropped() const { return m_dropped; }

        /// How many spans the ring holds: FRAMES_HELD times the spans per frame, or 0 when it times nothing.
        uint32_t slots() const { return static_cast<uint32_t>(m_queries.size() / 2); }

    private:
        std::vector<GLuint> m_queries;      ///< Two for each slot: its span's start, then its stop.
        uint64_t            m_started = 0;  ///< How many spans were started, and so the next one's number.
        uint64_t            m_read    = 0;  ///< The oldest span that is neither read nor dropped.
        uint64_t            m_dropped = 0;
        bool                m_open    = false;
};

} // namespace Vkm::OpenGL
