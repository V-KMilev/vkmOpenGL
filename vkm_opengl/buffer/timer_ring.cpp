#define VKM_LOG_CATEGORY "BUFFER"

#include "vkm_opengl/buffer/timer_ring.h"

#include <utility>

#include "vkm_log/assert.h"
#include "vkm_log/logger.h"

#include "vkm_opengl/detail/error_handle.h"
#include "vkm_opengl/detail/state.h"

namespace Vkm::OpenGL {

TimerRing::TimerRing(uint32_t spansPerFrame) {
    const bool held = VKM_GUARD(
        spansPerFrame > 0 && spansPerFrame <= MOST_SPANS_PER_FRAME,
        "a timer ring made for %u spans a frame, not 1 to %u",
        spansPerFrame,
        MOST_SPANS_PER_FRAME
    );
    if (!held) return;
    std::vector<GLuint> queries(size_t{2} * spansPerFrame * FRAMES_HELD);
    VKM_OPENGL_CHECK(glCreateQueries(GL_TIMESTAMP, static_cast<GLsizei>(queries.size()), queries.data()));
    if (!VKM_GUARD(queries.front() != 0, "a timer ring handed no names, as GL makes with no context current")) return;
    m_queries = std::move(queries);
    state().names += static_cast<uint32_t>(m_queries.size());

    GLint bits = 0;
    VKM_OPENGL_CHECK(glGetQueryiv(GL_TIMESTAMP, GL_QUERY_COUNTER_BITS, &bits));
    if (bits <= 0) {
        LOG_WARNING("The driver's GPU timer has no bits, so it times nothing: no span is read");
        release();
        return;
    }
    m_mask = bits >= 64 ? ~uint64_t{0} : (uint64_t{1} << bits) - 1;
}

TimerRing::~TimerRing() {
    release();
}

void TimerRing::release() noexcept {
    if (m_queries.empty()) return;
    VKM_OPENGL_CHECK(glDeleteQueries(static_cast<GLsizei>(m_queries.size()), m_queries.data()));
    state().names -= static_cast<uint32_t>(m_queries.size());
    m_queries.clear();
}

uint64_t TimerRing::start() {
    if (!VKM_GUARD(!m_open, "a span started while another is open")) return m_started - 1;
    const uint64_t span = m_started++;
    m_open = true;
    if (m_started - m_read > slots()) {
        ++m_read;
        ++m_dropped;
    }
    if (slots() > 0) VKM_OPENGL_CHECK(glQueryCounter(m_queries[2 * (span % slots())], GL_TIMESTAMP));
    return span;
}

void TimerRing::stop() {
    if (!VKM_GUARD(m_open, "a span stopped with none open")) return;
    m_open = false;
    if (slots() > 0) VKM_OPENGL_CHECK(glQueryCounter(m_queries[2 * ((m_started - 1) % slots()) + 1], GL_TIMESTAMP));
}

std::optional<TimerRing::Timed> TimerRing::read() {
    const uint64_t stopped = m_open ? m_started - 1 : m_started;
    if (m_read >= stopped) return std::nullopt;
    const GLuint* queries = &m_queries[2 * (m_read % slots())];
    GLint done = GL_FALSE;
    VKM_OPENGL_CHECK(glGetQueryObjectiv(queries[1], GL_QUERY_RESULT_AVAILABLE, &done));
    if (done == GL_FALSE) return std::nullopt;
    // A timestamp is available only once every earlier one is (ARB_timer_query), so the start's is there too.
    GLuint64 from = 0;
    GLuint64 to   = 0;
    VKM_OPENGL_CHECK(glGetQueryObjectui64v(queries[0], GL_QUERY_RESULT, &from));
    VKM_OPENGL_CHECK(glGetQueryObjectui64v(queries[1], GL_QUERY_RESULT, &to));
    return Timed{m_read++, (to - from) & m_mask};
}

} // namespace Vkm::OpenGL
