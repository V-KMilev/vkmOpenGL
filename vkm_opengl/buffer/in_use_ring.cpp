#define VKM_LOG_CATEGORY "BUFFER"

#include "vkm_opengl/buffer/in_use_ring.h"

#include <algorithm>
#include <cstdint>

#include "vkm_log/assert.h"

#include "vkm_opengl/detail/error_handle.h"
#include "vkm_opengl/detail/state.h"
#include "vkm_opengl/texture/multisample_texture.h"
#include "vkm_opengl/texture/texture.h"

namespace Vkm::OpenGL {

namespace {

constexpr uint32_t COPIED_BYTES      = sizeof(GLuint);  ///< From each buffer: a word, or the buffer where smaller.
constexpr int64_t  ROUND_NANOSECONDS = std::chrono::nanoseconds(InUseRing::ROUND).count();

// Counted in whole nanoseconds, so that a round's time gives each object exactly one turn.
size_t takeTurns(int64_t& owed, size_t count, std::chrono::nanoseconds elapsed) {
    owed += static_cast<int64_t>(count) * elapsed.count();
    const int64_t turns = owed / ROUND_NANOSECONDS;
    owed -= turns * ROUND_NANOSECONDS;
    return static_cast<size_t>(turns);
}

template <typename Kept>
Kept nextKept(const std::vector<Kept>& kept, size_t& next) {
    if (next >= kept.size()) next = 0;
    return kept[next++];
}

} // namespace

InUseRing::InUseRing()
    : m_bytes("in_use_bytes", COPIED_BYTES, nullptr, 0) {}

InUseRing::~InUseRing() = default;

void InUseRing::touch(std::chrono::nanoseconds elapsed) {
    const auto ago = static_cast<long long>(elapsed.count());
    if (!VKM_GUARD(ago >= 0, "an InUseRing given %lld ns since its last touch, a negative time", ago)) return;
    const std::chrono::nanoseconds counted = std::min<std::chrono::nanoseconds>(elapsed, ROUND);
    touchTextures(counted);
    touchBuffers(counted);
}

void InUseRing::touchTextures(std::chrono::nanoseconds elapsed) {
    State& record = state();
    // The ring's texture for each new format is made now, as the format comes, not at a turn long after.
    for (; record.texturesMet < record.keptTextures.size(); ++record.texturesMet) {
        const State::KeptTexture met = record.keptTextures[record.texturesMet];
        if (!owns(met.name)) copyInto(met.format, met.samples, met.width, met.height);
    }
    for (size_t turns = takeTurns(m_texturesOwed, record.keptTextures.size(), elapsed); turns > 0; --turns) {
        // A copy, as a texture that the ring makes adds to the list.
        const State::KeptTexture from = nextKept(record.keptTextures, record.nextTexture);
        if (owns(from.name)) continue;
        const GLuint into   = copyInto(from.format, from.samples, from.width, from.height);
        const GLenum target = from.samples != 0 ? GL_TEXTURE_2D_MULTISAMPLE : GL_TEXTURE_2D;
        const auto   across = static_cast<GLsizei>(from.width);
        const auto   down   = static_cast<GLsizei>(from.height);
        VKM_OPENGL_CHECK(
            glCopyImageSubData(from.name, from.target, 0, 0, 0, 0, into, target, 0, 0, 0, 0, across, down, 1)
        );
    }
}

void InUseRing::touchBuffers(std::chrono::nanoseconds elapsed) {
    State& record = state();
    for (size_t turns = takeTurns(m_buffersOwed, record.keptBuffers.size(), elapsed); turns > 0; --turns) {
        const State::KeptBuffer from = nextKept(record.keptBuffers, record.nextBuffer);
        if (from.name == m_bytes.id()) continue;
        const GLsizeiptr bytes = std::min(from.bytes, COPIED_BYTES);
        VKM_OPENGL_CHECK(glCopyNamedBufferSubData(from.name, m_bytes.id(), 0, 0, bytes));
    }
}

GLuint InUseRing::copyInto(GLenum format, uint32_t samples, uint32_t width, uint32_t height) {
    if (samples != 0) {
        const auto alike = [&](const MultisampleTexture& kept) {
            return kept.format() == format && kept.samples() == samples;
        };
        const auto same = std::find_if(m_samples.begin(), m_samples.end(), alike);
        if (same != m_samples.end()) return same->id();
        return m_samples.emplace_back("in_use_samples", format, 1, 1, samples).id();
    }
    const auto alike = [&](const Texture& kept) {
        const TextureShape& shape = kept.shape();
        return shape.format == format && shape.width == width && shape.height == height;
    };
    const auto same = std::find_if(m_corners.begin(), m_corners.end(), alike);
    if (same != m_corners.end()) return same->id();
    return m_corners.emplace_back("in_use_corner", TextureShape{GL_TEXTURE_2D, format, width, height}).id();
}

bool InUseRing::owns(GLuint texture) const {
    const auto named = [texture](const auto& held) { return held.id() == texture; };
    return std::any_of(m_corners.begin(), m_corners.end(), named)
        || std::any_of(m_samples.begin(), m_samples.end(), named);
}

} // namespace Vkm::OpenGL
