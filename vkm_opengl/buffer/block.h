#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <type_traits>
#include <utility>

#include "vkm_log/assert.h"

#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/core/gl.h"

namespace Vkm::OpenGL {

/**
 * @brief One struct a shader reads as a block, in a buffer of its own, sent only when it changed: the buffer and a copy of what it holds, kept in step by their one owner.
 *
 * Holds no buffer until the first send(). For a T a byte-for-byte compare says is unchanged: plain data with no padding left unset.
 */
template <typename T>
class Block {
    static_assert(
        std::is_trivially_copyable_v<T>,
        "a block is sent and compared byte for byte: plain data alone"
    );

    public:
        /// A block not yet sent: it binds nothing.
        explicit Block(std::string label) : m_label(std::move(label)) {}
        ~Block() = default;

        Block(const Block& other) = delete;
        Block& operator=(const Block& other) = delete;

        Block(Block && other) noexcept = default;
        Block& operator=(Block && other) noexcept = default;

        /**
         * @brief Send @p data, unless the buffer holds it already; the first send makes the buffer.
         *
         * @param data This frame's struct.
         */
        void send(const T& data) {
            sendPrefix(data, sizeof(T));
        }

        /**
         * @brief send() for a block whose count says how much of it is read: compares and sends the first @p activeSize bytes alone.
         *
         * The first send makes the buffer from the whole of @p data, so bytes past the prefix always hold what the copy does, and a prefix that shrinks and grows again compares against what is there.
         *
         * @param data       This frame's whole struct.
         * @param activeSize The bytes the shaders read this frame, at most sizeof(T): guarded in the consumer's own build, which compiles this template, so it follows VKM_LOG_ASSERTS or the consumer's NDEBUG, as every assert does.
         */
        void sendPrefix(const T& data, size_t activeSize) {
            const bool held = VKM_GUARD(
                activeSize <= sizeof(T),
                "%zu bytes read of a %zu byte block",
                activeSize,
                sizeof(T)
            );
            if (!held) return;
            if (m_buffer.id() == 0) {
                m_buffer = Buffer(m_label, sizeof(T), &data);
                m_held   = data;
                return;
            }
            if (std::memcmp(&data, &m_held, activeSize) == 0) return;
            m_buffer.update(&data, static_cast<uint32_t>(activeSize));
            std::memcpy(&m_held, &data, activeSize);
        }

        /**
         * @brief Bind the block to binding point @p point of @p target; nothing before the first send().
         *
         * @param target GL_UNIFORM_BUFFER or GL_SHADER_STORAGE_BUFFER.
         * @param point  The binding point the shader's block declares.
         */
        void bind(GLenum target, uint32_t point) const {
            bindRange(target, point, m_buffer.span());
        }

        /// Its buffer; empty before the first send().
        const Buffer& buffer() const { return m_buffer; }

    private:
        std::string m_label;
        Buffer      m_buffer;
        T           m_held{};  ///< What m_buffer holds.
};

} // namespace Vkm::OpenGL
