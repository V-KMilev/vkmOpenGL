#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

namespace Vkm::OpenGL {

/**
 * @brief Places a time of the GPU's timer, such as a TimerRing span's stop, on the CPU's steady clock.
 *
 * A reading takes the GPU's time between two of the CPU's. Half of how long it took is how far it can be off, its error. The clocks drift apart, so it reads again: at the next follow(), then each time twice as long after the last, until a placed time is off by more than both readings' errors; from then on when the drift it measured would reach one reading's error. A slow reading has a large error and so comes rarely: the readings take about the drift's share of the time, whatever one costs.
 *
 * A reading makes the driver catch up with the commands issued so far. So call follow() where the frame has already waited for them, such as before its first command.
 *
 * On a driver whose timer has no bits it places nothing.
 */
class GpuClock {
    public:
        using Now = std::chrono::steady_clock::time_point (*)();

        /**
         * @brief Make a clock that has read nothing yet.
         *
         * @param now The CPU's clock: steady_clock's, or a test's.
         */
        explicit GpuClock(Now now = std::chrono::steady_clock::now);
        ~GpuClock() = default;

        GpuClock(const GpuClock& other) = default;
        GpuClock& operator=(const GpuClock& other) = default;

        GpuClock(GpuClock && other) noexcept = default;
        GpuClock& operator=(GpuClock && other) noexcept = default;

        /// Read the GPU's time if a reading is due, from the context current now.
        void follow();

        /**
         * @brief When a time of the GPU's timer was, on the CPU's steady clock.
         *
         * @param gpuTime In nanoseconds, as a timestamp query gives it. Within half the timer's range of the last reading, either side.
         * @return None before the first reading, and where the timer has no bits.
         */
        std::optional<std::chrono::steady_clock::time_point> place(uint64_t gpuTime) const;

        /**
         * @brief The last reading's error: half of how long it took.
         *
         * Right after it, a placed time is off by no more.
         */
        std::chrono::steady_clock::duration error() const { return m_error; }

    private:
        /// Seconds from the last reading to @p gpuTime on the GPU's timer, negative before it.
        double sinceReading(uint64_t gpuTime) const;

    private:
        Now                                   m_now;
        bool                                  m_read = false;  ///< Whether a reading was taken.
        uint64_t                              m_gpu  = 0;      ///< The GPU's time at the last reading.
        std::chrono::steady_clock::time_point m_cpu;           ///< The CPU's at the same moment: the reading's middle.
        std::chrono::steady_clock::duration   m_error{};       ///< The last reading's error.
        std::chrono::steady_clock::time_point m_due;           ///< When the next reading is.
};

} // namespace Vkm::OpenGL
