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
 * @brief A struct that a shader reads as a block, in a buffer of its own, sent to the GPU only when it changed.
 *
 * @tparam T Plain data, compared byte by byte: set its padding too, or equal values count as changed.
 */
template <typename T>
class Block {
    static_assert(
        std::is_trivially_copyable_v<T>,
        "a block is sent and compared byte for byte: plain data alone"
    );

    public:
        /// Make a block that binds nothing until its first send().
        explicit Block(std::string label) : m_label(std::move(label)) {}
        ~Block() = default;

        Block(const Block& other) = delete;
        Block& operator=(const Block& other) = delete;

        Block(Block && other) noexcept = default;
        Block& operator=(Block && other) noexcept = default;

        /**
         * @brief Send @p data, unless the buffer holds it already.
         *
         * The first send makes the buffer.
         *
         * @param data The whole struct.
         */
        void send(const T& data) {
            sendPrefix(data, sizeof(T));
        }

        /**
         * @brief Send only the first @p activeSize bytes of @p data, unless the buffer holds them already.
         *
         * The first send makes the buffer from the whole of @p data.
         *
         * @param data       The whole struct.
         * @param activeSize How many bytes the shaders read, at most sizeof(T). The check follows the asserts of the consumer's build, not the library's.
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
         * @brief Bind the block.
         *
         * Before the first send() it does nothing.
         *
         * @param target GL_UNIFORM_BUFFER or GL_SHADER_STORAGE_BUFFER.
         * @param point  The binding point that the shader's block declares.
         */
        void bind(GLenum target, uint32_t point) const {
            bindRange(target, point, m_buffer.span());
        }

        /// The block's buffer, empty before the first send().
        const Buffer& buffer() const { return m_buffer; }

    private:
        std::string m_label;
        Buffer      m_buffer;
        T           m_held{};  ///< What m_buffer holds.
};

} // namespace Vkm::OpenGL
