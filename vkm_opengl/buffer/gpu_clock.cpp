#define VKM_LOG_CATEGORY "BUFFER"

#include "vkm_opengl/buffer/gpu_clock.h"

#include <cmath>

#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/detail/error_handle.h"
#include "vkm_opengl/detail/state.h"

namespace Vkm::OpenGL {

namespace {

double secondsOf(std::chrono::steady_clock::duration span) {
    return std::chrono::duration<double>(span).count();
}

} // namespace

GpuClock::GpuClock(Now now)
    : m_now(now) {}

void GpuClock::follow() {
    if (state().timerMask == 0 || (m_read && m_now() < m_due)) return;
    const std::chrono::steady_clock::time_point before = m_now();
    GLint64 gpu = 0;
    VKM_OPENGL_CHECK(glGetInteger64v(GL_TIMESTAMP, &gpu));
    const std::chrono::steady_clock::time_point after = m_now();

    const std::chrono::steady_clock::time_point middle = before + (after - before) / 2;
    const uint64_t                              read   = static_cast<uint64_t>(gpu) & state().timerMask;
    const std::chrono::steady_clock::duration   error  = (after - before) / 2;
    // The first reading is followed at once, so that two give the drift a start.
    double wait = 0.0;
    if (m_read) {
        const double since = secondsOf(middle - m_cpu);
        const double off   = std::abs(since - sinceReading(read));
        // Twice as long while the drift hides in the two readings' errors; once it shows, as long as it takes to reach one's.
        wait = off > secondsOf(error + m_error) ? since * secondsOf(error) / off : 2.0 * since;
    }
    m_gpu   = read;
    m_cpu   = middle;
    m_error = error;
    m_due   = middle + std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(wait));
    m_read  = true;
}

std::optional<std::chrono::steady_clock::time_point> GpuClock::place(uint64_t gpuTime) const {
    if (!m_read) return std::nullopt;
    return m_cpu + std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(sinceReading(gpuTime)));
}

double GpuClock::sinceReading(uint64_t gpuTime) const {
    // The timer wraps at its mask, so the nearer way round is the right one.
    const uint64_t ahead  = (gpuTime - m_gpu) & state().timerMask;
    const uint64_t behind = (m_gpu - gpuTime) & state().timerMask;
    return ahead <= behind ? static_cast<double>(ahead) * 1e-9 : -static_cast<double>(behind) * 1e-9;
}

} // namespace Vkm::OpenGL
