#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/buffer/fence.h"

namespace Vkm::OpenGL {

/**
 * @brief Per-frame data written straight into memory the GPU reads: one persistently mapped buffer, cut into FRAMES regions taken in turn.
 *
 * A region opens on the first write() after the last endFrame(), waiting first until the GPU has finished the frame that last used it, and endFrame() fences it. So the CPU never writes what the GPU still reads, never waits on the frame it is building, and the driver never has to copy or rename a buffer to let a draw keep its old contents: what glBufferSubData into a buffer in flight costs. Writes between frames join the region the next endFrame() fences.
 *
 * Spans are aligned for any use: a storage block's range, an instanced vertex stream, indirect commands. A region too small for a frame doubles, up to MOST_REGION_BYTES, into a new buffer; the old one is retired.
 */
class StreamRing {
    public:
        static constexpr uint32_t FRAMES            = 3;        ///< The CPU writes one frame while the GPU may still read the two before: the one it draws and one queued behind it. Any count is safe, as a region opens only once the frame that last used it is done.
        static constexpr uint32_t MOST_REGION_BYTES = 1u << 30;  ///< The most a region holds, and so one write(): FRAMES of them fit a buffer's 32-bit size.

        static_assert(
            uint64_t{FRAMES} * MOST_REGION_BYTES <= UINT32_MAX,
            "the ring's buffer has a 32-bit size"
        );

        /// An empty ring; nothing is allocated before the first write().
        StreamRing();
        ~StreamRing();

        StreamRing(const StreamRing& other) = delete;
        StreamRing& operator=(const StreamRing& other) = delete;

        StreamRing(StreamRing && other) = delete;
        StreamRing& operator=(StreamRing && other) = delete;

        /**
         * @brief Copy @p bytes of @p data into the open region.
         *
         * @param data  Copied before this returns; never null, but for none.
         * @param bytes How many, at most MOST_REGION_BYTES. None writes nothing.
         * @return Where they went; an empty span for none, and with the library's asserts off for what is refused.
         */
        BufferSpan write(const void* data, uint32_t bytes);

        /// Fence the open region: the GPU commands issued so far are the last to read it.
        void endFrame();

        /**
         * @brief Delete @p buffer once no frame that could read it is in flight: FRAMES frames ended from now.
         *
         * A buffer deleted while the GPU still reads it stalls the driver until the GPU is done.
         *
         * @param buffer Moved in: no one else holds it.
         */
        void retire(Buffer buffer);

    private:
        struct Retired {
            Buffer   buffer;
            uint32_t frame = 0;  ///< The frame it was let go of in; deleted FRAMES frames on.
        };

    private:
        /// Open the next region, waiting for the GPU to finish the frame that last used it.
        void open();

        /// Make the buffer, or move to a new one whose regions hold at least @p bytes and twice the old, up to MOST_REGION_BYTES.
        void grow(uint32_t bytes);

        /// Unmap the buffer, before it goes.
        void unmap() noexcept;

    private:
        Buffer   m_buffer;
        uint8_t* m_mapped      = nullptr;
        uint32_t m_regionBytes = 0;
        uint32_t m_region      = 0;  ///< The region open, or last open.
        uint32_t m_cursor      = 0;  ///< Bytes of it taken.
        uint32_t m_alignment   = 0;  ///< Every span's, asked of the driver with the first buffer.
        uint32_t m_frame       = 0;  ///< Frames ended.
        bool     m_open        = false;

        std::array<Fence, FRAMES> m_fences;
        std::vector<Retired>      m_retired;
};

/**
 * @brief Per-frame data the GPU reads many times a frame: written through a StreamRing, then copied once into a buffer in the GPU's own memory.
 *
 * A ring's memory may sit on the CPU's side of the bus, where every pass reading it fetches it across, and those fetches take memory bandwidth from the CPU. One copy a frame, ordered after the last frame's reads, keeps the ring's no-wait write and reads at video memory speed.
 */
class DeviceStream {
    public:
        /**
         * @brief A stream holding nothing yet.
         *
         * @param label What a debugger shows its buffer as.
         */
        explicit DeviceStream(std::string label);
        ~DeviceStream() = default;

        DeviceStream(const DeviceStream& other) = delete;
        DeviceStream& operator=(const DeviceStream& other) = delete;

        DeviceStream(DeviceStream && other) = delete;
        DeviceStream& operator=(DeviceStream && other) = delete;

        /**
         * @brief Write @p bytes of @p data through @p ring and copy them into the device buffer.
         *
         * @param ring  The frame's ring.
         * @param data  Copied into the ring before this returns; never null, but for none.
         * @param bytes How many, at most StreamRing::MOST_REGION_BYTES. None copies nothing and leaves span() empty.
         * @return The device buffer's range holding them, from offset 0, as span() then answers; empty for none, or for what the ring's write() refuses, which leaves span() as it was.
         */
        BufferSpan upload(StreamRing& ring, const void* data, uint32_t bytes);

        /**
         * @brief Write @p bytes of @p data through @p ring over the device buffer from @p offset, leaving the rest as it was.
         *
         * @param ring   The frame's ring.
         * @param offset Where in the device buffer they go; with @p bytes, within span().
         * @param data   Copied into the ring before this returns; never null, but for none.
         * @param bytes  How many, at most StreamRing::MOST_REGION_BYTES. None, or what the ring's write() refuses, writes nothing.
         */
        void patch(StreamRing& ring, uint32_t offset, const void* data, uint32_t bytes);

        /**
         * @brief Make span() @p bytes long, keeping what it holds up to the shorter of the two.
         *
         * Bytes past the old length are undefined until patched. Growing past the buffer moves it into a larger one on the device, half again as long as @p bytes, as far as a 32-bit size goes; @p ring retires the old.
         *
         * @param ring  The frame's ring.
         * @param bytes The new length.
         */
        void resize(StreamRing& ring, uint32_t bytes);

        /// The device buffer's range from offset 0, as long as the last upload() or resize() made it; empty before either.
        BufferSpan span() const { return BufferSpan{m_buffer.id(), 0, m_bytes}; }

    private:
        std::string m_label;
        Buffer      m_buffer;
        uint32_t    m_bytes = 0;  ///< span()'s length.
};

} // namespace Vkm::OpenGL
