#define VKM_LOG_CATEGORY "BUFFER"

#include "vkm_opengl/buffer/fence.h"

#include <utility>

#include "vkm_log/logger.h"

#include "vkm_opengl/detail/error_handle.h"
#include "vkm_opengl/detail/state.h"

namespace Vkm::OpenGL {

namespace {

constexpr GLuint64 ONE_SECOND = 1000000000u;  ///< In the nanoseconds glClientWaitSync takes.

} // namespace

Fence::~Fence() {
    release();
}

Fence::Fence(Fence && other) noexcept
    : m_sync(std::exchange(other.m_sync, nullptr)) {}

Fence& Fence::operator=(Fence && other) noexcept {
    if (this != &other) {
        release();
        m_sync = std::exchange(other.m_sync, nullptr);
    }
    return *this;
}

void Fence::release() noexcept {
    if (m_sync == nullptr) return;
    VKM_OPENGL_CHECK(glDeleteSync(m_sync));
    --state().names;
    m_sync = nullptr;
}

void Fence::place() {
    release();
    VKM_OPENGL_CHECK(m_sync = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0));
    if (m_sync != nullptr) ++state().names;
}

bool Fence::passed() {
    if (m_sync == nullptr) return true;
    GLenum status = GL_TIMEOUT_EXPIRED;
    // Flushed: GL lets a driver hold back a fence never flushed, so a poll with nothing else issued could answer no forever.
    VKM_OPENGL_CHECK(status = glClientWaitSync(m_sync, GL_SYNC_FLUSH_COMMANDS_BIT, 0));
    if (status == GL_TIMEOUT_EXPIRED) return false;
    if (status != GL_ALREADY_SIGNALED && status != GL_CONDITION_SATISFIED) {
        // Checked again, it would fail again: the fence goes, so the failure is said once.
        LOG_ERROR("A check of a fence failed (0x%x): what it marked may not have finished", status);
        release();
        return false;
    }
    release();
    return true;
}

void Fence::wait() {
    if (m_sync == nullptr) return;
    // Flushed on the first wait, so the fence reaches the GPU rather than waiting forever. Giving up would let what the fence guards be written while the GPU still reads it, so the wait goes on, said once.
    GLbitfield flags  = GL_SYNC_FLUSH_COMMANDS_BIT;
    GLenum     status = GL_TIMEOUT_EXPIRED;
    for (int seconds = 0;; ++seconds) {
        VKM_OPENGL_CHECK(status = glClientWaitSync(m_sync, flags, ONE_SECOND));
        flags = 0;
        if (status != GL_TIMEOUT_EXPIRED) break;
        if (seconds == 0) LOG_WARNING("The GPU has not finished what a fence marks in a second; waiting on");
    }
    if (status != GL_ALREADY_SIGNALED && status != GL_CONDITION_SATISFIED) {
        LOG_ERROR("A wait on a fence failed (0x%x): what it marked may not have finished", status);
    }
    release();
}

} // namespace Vkm::OpenGL
