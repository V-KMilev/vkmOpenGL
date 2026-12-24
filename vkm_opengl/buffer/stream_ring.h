#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/buffer/fence.h"

namespace Vkm::OpenGL {

/**
 * @brief A ring of memory for data the CPU writes anew each frame, which the GPU reads where it was written.
 *
 * A frame is everything issued from one endFrame() to the next. Each frame writes into a region of its own, one of FRAMES_IN_FLIGHT, and each region is a buffer of its own, all made in one frame. A frame's first write(), or its endFrame() when it wrote nothing, opens its region: it waits until the GPU has finished the frame that last used it.
 *
 * A write that does not fit its region moves the region to a larger buffer, as grownTo() says. Each other region moves to one as large when it next opens, so the growth of the other regions is paid one buffer a frame. A frame that outgrows its own region while it writes makes one more each time. When the driver maps no memory for a region, the program stops, because what the frame writes would have nowhere to go.
 *
 * To allocate nothing in play, give the ring its room before, as it is made or with reserve(), and end frames until sized(). roomFor() says how much several writes need. In play, end the frame when fits() answers no.
 */
class StreamRing {
    public:
        static constexpr uint32_t FRAMES_IN_FLIGHT  = 3;         ///< The most frames the GPU has not finished while every frame writes: the one being written, one queued and the one being drawn. Once this many more frames have ended, the GPU has finished a frame that wrote (docs/how-it-works.md, "Per-frame data").
        static constexpr uint32_t MOST_REGION_BYTES = 1u << 30;  ///< The most that one write() takes.

        /**
         * @brief Make an empty ring that sizes itself.
         *
         * The first write() makes its regions, with room for it.
         */
        StreamRing() = default;

        /**
         * @brief Make an empty ring with regions of @p regionBytes.
         *
         * The first frame makes them, also one that writes nothing.
         *
         * @param regionBytes 1 to MOST_REGION_BYTES. With the library's asserts off, any other size makes a ring that sizes itself.
         */
        explicit StreamRing(uint32_t regionBytes);

        ~StreamRing();

        StreamRing(const StreamRing& other) = delete;
        StreamRing& operator=(const StreamRing& other) = delete;

        StreamRing(StreamRing && other) = delete;
        StreamRing& operator=(StreamRing && other) = delete;

        /**
         * @brief Copy @p bytes of @p data into this frame's region.
         *
         * @param data  Copied before this returns. Null only when @p bytes is 0.
         * @param bytes At most MOST_REGION_BYTES. 0 writes nothing.
         * @return Where the bytes are, aligned for a storage block, a uniform block, vertices or indirect commands. Empty for 0 bytes, and with the library's asserts off for a write that was refused.
         */
        BufferSpan write(const void* data, uint32_t bytes);

        /**
         * @brief Whether the next write(), of @p bytes, fits its region, so that the region does not move to a larger buffer.
         *
         * @param bytes What one write takes, or what roomFor() answers for several. 0 always fits. More than a region holds never does, and a ring that sizes itself has no room before its first write() or reserve().
         * @return The answer, with the span's alignment counted. Between frames it is for the region that the next write() opens.
         */
        bool fits(uint64_t bytes) const;

        /**
         * @brief The room that several writes in one frame take at most.
         *
         * It counts the gap after each write but the last, which the ring leaves so that every span can be bound.
         *
         * @param bytes  The bytes of all the writes together.
         * @param writes How many writes there are. 0 counts as one.
         * @return In bytes. It may be more than MOST_REGION_BYTES, which no region holds.
         */
        static uint64_t roomFor(uint64_t bytes, uint32_t writes);

        /**
         * @brief Give every region room for @p bytes.
         *
         * Each region moves to a buffer that large when it next opens, one a frame. A ring that has none yet makes them all in its next frame, also one that writes nothing.
         *
         * @param bytes At most MOST_REGION_BYTES. No more than the regions have room for changes nothing.
         */
        void reserve(uint32_t bytes);

        /// Whether every region has the room that the ring gives its regions now, so that no write that fits makes a buffer. A ring that gives none yet answers true.
        bool sized() const;

        /**
         * @brief End the frame.
         *
         * The commands issued so far are the last that may read what it wrote.
         *
         * Every frame counts toward FRAMES_IN_FLIGHT, also one that wrote nothing.
         */
        void endFrame();

        /**
         * @brief Delete @p buffer once FRAMES_IN_FLIGHT more frames have ended, when the GPU reads it no more.
         *
         * @param buffer The buffer, moved in.
         */
        void retire(Buffer buffer);

    private:
        struct Region {
            Buffer   buffer;
            uint8_t* mapped = nullptr;
            Fence    fence;  ///< Placed as the last frame that wrote into it ended.
        };

        struct Retired {
            Buffer   buffer;
            uint32_t frame = 0;  ///< The frame it was retired in.
        };

    private:
        /// Wait for the next region, then open it, delete the retired buffers that no frame reads any more, and move the region to a larger buffer if it has less room than the ring gives.
        void open();

        /// Move the open region to a new buffer of m_regionBytes, or make every region's where the ring has made none.
        void remake();

        /**
         * @brief Move @p region to a new buffer of m_regionBytes, mapped.
         *
         * One the open frame wrote into is retired, and any other deleted.
         */
        void make(Region& region);

        /// Unmap @p region's buffer, if it is mapped.
        static void unmap(Region& region) noexcept;

    private:
        uint32_t m_regionBytes = 0;  ///< The room every region is given, as each next opens. 0 until a ring that sizes itself is written or given room. A region's buffer is exactly this long, so fits() answers the same before it is made as after.
        uint32_t m_region      = 0;  ///< The open region, or the last one opened.
        uint32_t m_cursor      = 0;  ///< Where the next span starts in the open region, aligned. 0 between frames.
        uint32_t m_frame       = 0;  ///< How many frames have ended.
        bool     m_open        = false;  ///< From the frame's first write to its end.

        std::array<Region, FRAMES_IN_FLIGHT> m_regions;
        std::vector<Retired>                 m_retired;
};

/**
 * @brief Data that the GPU reads many times in a frame.
 *
 * It is written through a StreamRing, then copied once into the GPU's own memory.
 */
class DeviceStream {
    public:
        /**
         * @brief Make a stream that holds nothing.
         *
         * @param label The name a GPU debugger shows for its buffer.
         */
        explicit DeviceStream(std::string label);
        ~DeviceStream() = default;

        DeviceStream(const DeviceStream& other) = delete;
        DeviceStream& operator=(const DeviceStream& other) = delete;

        DeviceStream(DeviceStream && other) = delete;
        DeviceStream& operator=(DeviceStream && other) = delete;

        /**
         * @brief Replace what the stream holds with @p bytes of @p data.
         *
         * @param ring  The ring that this frame writes to.
         * @param data  Copied before this returns. Null only when @p bytes is 0.
         * @param bytes At most StreamRing::MOST_REGION_BYTES. 0 empties the stream.
         * @return The new span(). Empty for 0 bytes, and for a write the ring refused, which leaves the stream as it was.
         */
        BufferSpan upload(StreamRing& ring, const void* data, uint32_t bytes);

        /**
         * @brief Overwrite part of the stream, and leave the rest as it was.
         *
         * @param ring   The ring that this frame writes to.
         * @param offset Where in the stream the bytes go. They must end within span().
         * @param data   Copied before this returns. Null only when @p bytes is 0.
         * @param bytes  At most StreamRing::MOST_REGION_BYTES. 0 writes nothing, and neither does a write the ring refused.
         */
        void patch(StreamRing& ring, uint32_t offset, const void* data, uint32_t bytes);

        /**
         * @brief Make room for @p bytes, so that the stream keeps its buffer up to that length.
         *
         * What it holds and its length stay as they are.
         *
         * @param ring  The ring that this frame writes to. It retires the buffer that is too small.
         * @param bytes With no more than the stream has room for, nothing changes.
         */
        void reserve(StreamRing& ring, uint32_t bytes);

        /**
         * @brief Change the stream's length, and keep what it holds up to the shorter of the two lengths.
         *
         * @param ring  The ring that this frame writes to. It retires the buffer that the stream outgrows.
         * @param bytes The new length of span(). Bytes past the old length are undefined until patched.
         */
        void resize(StreamRing& ring, uint32_t bytes);

        /**
         * @brief What the stream holds, as long as the last upload() or resize() made it.
         *
         * Empty before either.
         */
        BufferSpan span() const { return BufferSpan{m_buffer.id(), 0, m_bytes}; }

    private:
        std::string m_label;
        Buffer      m_buffer;
        uint32_t    m_bytes = 0;  ///< The length of span().
};

} // namespace Vkm::OpenGL
