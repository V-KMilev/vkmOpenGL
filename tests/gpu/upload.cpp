// What an upload, a copy or a clear leaves in a buffer, a block or a texture, and what is refused.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "vkm_opengl/buffer/block.h"
#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/buffer/stream_ring.h"
#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/target/frame_buffer.h"
#include "vkm_opengl/texture/multisample_texture.h"
#include "vkm_opengl/texture/texture.h"
#include "vkm_opengl/texture/texture_view.h"

#include "gpu/context.h"
#include "refused.h"
#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

using namespace Vkm::OpenGL;
using Vkm::OpenGLTest::REFUSED;

namespace {

struct Counted {
    uint32_t count    = 0;
    uint32_t items[4] = {};
};

Counted held(const Block<Counted>& block) {
    Counted counted;
    block.buffer().read(0, sizeof(counted), &counted);
    return counted;
}

std::vector<uint8_t> texelsOf(const Texture& texture, uint32_t level, GLenum format = GL_RGBA) {
    const size_t channels = format == GL_RED ? 1 : 4;
    std::vector<uint8_t> texels(
        channels * texture.width(level) * texture.height(level) * texture.layers(level)
    );
    const auto room = static_cast<GLsizei>(texels.size());
    glGetTextureImage(texture.id(), static_cast<GLint>(level), format, GL_UNSIGNED_BYTE, room, texels.data());
    return texels;
}

GLuint attachedTo(const FrameBuffer& framebuffer) {
    GLint name = -1;
    const GLenum asked = GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME;
    glGetNamedFramebufferAttachmentParameteriv(framebuffer.id(), GL_COLOR_ATTACHMENT0, asked, &name);
    return static_cast<GLuint>(name);
}

std::vector<uint8_t> bytesFrom(uint8_t first, size_t count) {
    std::vector<uint8_t> bytes(count);
    for (size_t i = 0; i < count; ++i) bytes[i] = static_cast<uint8_t>(first + i);
    return bytes;
}

std::vector<uint8_t> solidBlocks(GLenum format, uint8_t first, size_t count) {
    const size_t bytes = format == GL_COMPRESSED_RG_RGTC2 ? 16 : 8;
    // The first byte of each channel's block is the value of all its texels, because the rest is 0.
    std::vector<uint8_t> blocks(bytes * count, 0);
    for (size_t i = 0; i < count; ++i) {
        blocks[bytes * i] = static_cast<uint8_t>(first + i);
        if (bytes == 16) blocks[bytes * i + 8] = static_cast<uint8_t>(255 - first - i);
    }
    return blocks;
}

size_t blocksAcross(uint32_t texels) {
    return (size_t{texels} + 3) / 4;
}

uint32_t byteCount(const std::vector<uint8_t>& bytes) {
    return static_cast<uint32_t>(bytes.size());
}

BufferSpan streamed(StreamRing& ring, const std::vector<uint8_t>& bytes) {
    // So that the span does not start at the buffer's start.
    const uint8_t before = 250;
    ring.write(&before, sizeof(before));
    return ring.write(bytes.data(), byteCount(bytes));
}

void fillCounting(Texture& texture) {
    for (uint32_t level = 0; level < texture.shape().levels; ++level) {
        const size_t across = blocksAcross(texture.width(level));
        const size_t down   = blocksAcross(texture.height(level));
        const size_t count  = across * down * texture.layers(level);
        const std::vector<uint8_t> blocks = solidBlocks(texture.shape().format, 1, count);
        texture.uploadCompressed(level, blocks.data(), byteCount(blocks));
    }
}

std::vector<std::vector<uint8_t>> chainOf(const Texture& texture) {
    std::vector<std::vector<uint8_t>> levels;
    for (uint32_t level = 0; level < texture.shape().levels; ++level) {
        levels.push_back(texelsOf(texture, level));
    }
    return levels;
}

size_t texelAt(const Texture& texture, const TextureRegion& region, uint32_t x, uint32_t y) {
    // In what texelsOf() reads of the level, four channels a texel.
    const size_t row = size_t{region.layer} * texture.height(region.level) + region.offset.y + y;
    return 4 * (row * texture.width(region.level) + region.offset.x + x);
}

void checkTexelsUploaded(Texture& texture, const TextureRegion& region, uint32_t rowLength) {
    // From the rectangle's first texel to its last, and no further.
    const std::vector<uint8_t> pixels = bytesFrom(100, size_t{rowLength} * (region.size.y - 1) + region.size.x);
    std::vector<std::vector<uint8_t>> held = chainOf(texture);
    StreamRing ring;
    texture.uploadRegion(region, GL_RED, GL_UNSIGNED_BYTE, streamed(ring, pixels), rowLength);
    for (uint32_t y = 0; y < region.size.y; ++y) {
        for (uint32_t x = 0; x < region.size.x; ++x) {
            held[region.level][texelAt(texture, region, x, y)] = pixels[size_t{y} * rowLength + x];
        }
    }
    CHECK(chainOf(texture) == held);
}

void checkBlocksUploaded(Texture& texture, const TextureRegion& region) {
    const GLenum format = texture.shape().format;
    const size_t across = blocksAcross(region.size.x);
    const std::vector<uint8_t> blocks = solidBlocks(format, 100, across * blocksAcross(region.size.y));
    std::vector<std::vector<uint8_t>> held = chainOf(texture);
    StreamRing ring;
    texture.uploadCompressedRegion(region, streamed(ring, blocks));
    for (uint32_t y = 0; y < region.size.y; ++y) {
        for (uint32_t x = 0; x < region.size.x; ++x) {
            const auto   value = static_cast<uint8_t>(100 + y / 4 * across + x / 4);
            const size_t at    = texelAt(texture, region, x, y);
            held[region.level][at] = value;
            if (format == GL_COMPRESSED_RG_RGTC2) held[region.level][at + 1] = 255 - value;
        }
    }
    CHECK(chainOf(texture) == held);
}

} // namespace

TEST("a block sends its value when it changed, and always knows what the GPU holds") {
    Vkm::OpenGLTest::requireContext();
    constexpr size_t PREFIX = 2 * sizeof(uint32_t);
    Block<Counted> block("counted");
    CHECK(block.buffer().id() == 0u);

    // The first send makes the buffer from the whole block.
    const Counted first = {1, {2, 3, 4, 5}};
    block.sendPrefix(first, PREFIX);
    REQUIRE(block.buffer().id() != 0u);
    CHECK(held(block).items[3] == 5u);
    // Equals what the block would think that the GPU holds if it had kept only the prefix.
    block.send(Counted{1, {2, 0, 0, 0}});
    CHECK(held(block).items[3] == 0u);

    const Counted second = {2, {6, 7, 8, 9}};
    block.send(second);
    CHECK(held(block).count == 2u);
    CHECK(held(block).items[3] == 9u);

    // Written without the block's knowledge, so that a value shows only if it is sent.
    glNamedBufferSubData(block.buffer().id(), 0, sizeof(first), &first);
    block.send(second);
    CHECK(held(block).count == 1u);
    const Counted pastPrefix = {2, {6, 0, 0, 0}};
    block.sendPrefix(pastPrefix, PREFIX);
    CHECK(held(block).count == 1u);
}

TEST("an upload fills one whole level of any kind of texture") {
    Vkm::OpenGLTest::requireContext();
    Texture flat("flat", {GL_TEXTURE_2D, GL_RGBA8, 4, 2, 1, 2});
    Texture layers("layers", {GL_TEXTURE_2D_ARRAY, GL_RGBA8, 2, 2, 3, 1});
    Texture volume("volume", {GL_TEXTURE_3D, GL_RGBA8, 2, 2, 4, 2});
    Texture cube("cube", {GL_TEXTURE_CUBE_MAP, GL_RGBA8, 2, 2, 1, 1});
    Texture cubes("cubes", {GL_TEXTURE_CUBE_MAP_ARRAY, GL_RGBA8, 2, 2, 2, 1});
    for (Texture* texture : {&flat, &layers, &volume, &cube, &cubes}) {
        const uint32_t level = texture->shape().levels - 1;
        const auto     bytes = size_t{4} * texture->width(
            level
        ) * texture->height(level) * texture->layers(level);
        const std::vector<uint8_t> pixels = bytesFrom(1, bytes);
        texture->upload(level, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        CHECK(texelsOf(*texture, level) == pixels);
    }

    Texture blocks("blocks", {GL_TEXTURE_2D, GL_COMPRESSED_RED_RGTC1, 4, 4});
    const std::vector<uint8_t> white = solidBlocks(GL_COMPRESSED_RED_RGTC1, 255, 1);
    blocks.uploadCompressed(0, white.data(), byteCount(white));
    CHECK(texelsOf(blocks, 0, GL_RED) == std::vector<uint8_t>(16, 255));
}

TEST("uploading a rectangle changes only the texels inside it") {
    Vkm::OpenGLTest::requireContext();
    // The levels of the first are 7x4, 3x2 and 1x1.
    Texture flat("flat", {GL_TEXTURE_2D, GL_R8, 7, 4, 1, 3});
    Texture layers("layers", {GL_TEXTURE_2D_ARRAY, GL_R8, 2, 2, 3});
    Texture cube("cube", {GL_TEXTURE_CUBE_MAP, GL_R8, 2, 2});
    Texture cubes("cubes", {GL_TEXTURE_CUBE_MAP_ARRAY, GL_R8, 2, 2, 2});
    Texture volume("volume", {GL_TEXTURE_3D, GL_R8, 2, 2, 4});
    for (Texture* texture : {&flat, &layers, &cube, &cubes, &volume}) {
        for (uint32_t level = 0; level < texture->shape().levels; ++level) {
            texture->clear(level, GL_RED, GL_UNSIGNED_BYTE, nullptr);
        }
    }

    struct Row {
        const char*   what;
        Texture&      texture;
        TextureRegion region;  ///< {level, layer, offset, size}.
        uint32_t      rowLength;
    };
    const Row rows[] = {
        {"inside a level", flat, {0, 0, {1, 1}, {2, 2}}, 2},
        {"the first texel", flat, {0, 0, {0, 0}, {1, 1}}, 1},
        {"the last corner", flat, {0, 0, {5, 3}, {2, 1}}, 2},
        {"the last level", flat, {2, 0, {0, 0}, {1, 1}}, 1},
        {"a layer", layers, {0, 1, {1, 0}, {1, 1}}, 1},
        {"a face", cube, {0, 4, {1, 0}, {1, 1}}, 1},
        {"a face of the second cube", cubes, {0, 10, {1, 0}, {1, 1}}, 1},
        {"a slice", volume, {0, 2, {1, 0}, {1, 1}}, 1},
        {"a whole level, of an image one texel wider", flat, {0, 0, {0, 0}, {7, 4}}, 8},
        {"out of an image of the level's width", flat, {0, 0, {2, 1}, {3, 2}}, 7},
    };
    for (const Row& row : rows) {
        std::printf("  %s\n", row.what);
        checkTexelsUploaded(row.texture, row.region, row.rowLength);
    }

    // Its rows are read as they are, not seven apart, and not four as GL's own alignment would have it.
    Texture narrow("narrow", {GL_TEXTURE_2D, GL_R8, 3, 3});
    narrow.upload(0, GL_RED, GL_UNSIGNED_BYTE, bytesFrom(1, 3 * 7).data());
    CHECK(texelsOf(narrow, 0, GL_RED) == bytesFrom(1, 9));
}

TEST("a rectangle of any pixel format is uploaded from exactly its own bytes") {
    Vkm::OpenGLTest::requireContext();
    struct Pixel {
        GLenum   stored;
        GLenum   format;
        GLenum   type;
        uint32_t bytes;
    };
    const std::array<Pixel, 12> pixels = {{
        {GL_R8, GL_RED, GL_UNSIGNED_BYTE, 1},
        {GL_RG8, GL_RG, GL_UNSIGNED_BYTE, 2},
        {GL_RGB8, GL_RGB, GL_UNSIGNED_BYTE, 3},
        {GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 4},
        {GL_R16F, GL_RED, GL_HALF_FLOAT, 2},
        {GL_RGB16F, GL_RGB, GL_HALF_FLOAT, 6},
        {GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, 8},
        {GL_RG32F, GL_RG, GL_FLOAT, 8},
        {GL_RGBA32F, GL_RGBA, GL_FLOAT, 16},
        {GL_RGB10_A2, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, 4},
        {GL_R11F_G11F_B10F, GL_RGB, GL_UNSIGNED_INT_10F_11F_11F_REV, 4},
        {GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, 4},
    }};
    StreamRing ring;
    for (const Pixel& pixel : pixels) {
        Texture texture("texture", {GL_TEXTURE_2D, pixel.stored, 4, 4});
        const std::vector<uint8_t> given = bytesFrom(1, size_t{2} * 2 * pixel.bytes);
        texture.uploadRegion({0, 0, {1, 1}, {2, 2}}, pixel.format, pixel.type, streamed(ring, given), 2);
        std::vector<uint8_t> held(given.size());
        const auto room = static_cast<GLsizei>(held.size());
        glGetTextureSubImage(texture.id(), 0, 1, 1, 0, 2, 2, 1, pixel.format, pixel.type, room, held.data());
        CHECK(held == given);
    }
    CHECK(glGetError() == GL_NO_ERROR);
}

TEST("uploading a rectangle of compressed blocks changes only the texels inside it") {
    Vkm::OpenGLTest::requireContext();
    // {level, layer, offset, size}. The levels are 18x22, 9x11, 4x5, 2x2 and 1x1.
    const std::array<TextureRegion, 8> regions = {{
        {0, 1, {4, 8}, {8, 4}},
        {0, 0, {12, 16}, {6, 6}},
        {0, 2, {0, 20}, {18, 2}},
        {1, 1, {8, 0}, {1, 11}},
        {1, 2, {0, 0}, {9, 11}},
        {2, 1, {0, 4}, {4, 1}},
        {3, 1, {0, 0}, {2, 2}},
        {4, 1, {0, 0}, {1, 1}},
    }};
    for (const GLenum format : {GL_COMPRESSED_RED_RGTC1, GL_COMPRESSED_RG_RGTC2}) {
        Texture filled("filled", {GL_TEXTURE_2D_ARRAY, format, 18, 22, 3, 5});
        fillCounting(filled);
        for (const TextureRegion& region : regions) {
            checkBlocksUploaded(filled, region);
            // The library copies into a texture's first rectangle, and then uploads it.
            Texture fresh("fresh", filled.shape());
            fillCounting(fresh);
            checkBlocksUploaded(fresh, region);
        }
        Texture flat("flat", {GL_TEXTURE_2D, format, 8, 8});
        Texture cube("cube", {GL_TEXTURE_CUBE_MAP, format, 8, 8});
        Texture cubes("cubes", {GL_TEXTURE_CUBE_MAP_ARRAY, format, 8, 8, 2});
        for (Texture* texture : {&flat, &cube, &cubes}) {
            fillCounting(*texture);
            // Neither the first face nor the last, where there are several.
            checkBlocksUploaded(*texture, {0, texture->layers() * 2 / 3, {4, 0}, {4, 4}});
        }
    }
    CHECK(glGetError() == GL_NO_ERROR);
}

TEST("every compressed format of OpenGL's own takes blocks of the size that the driver stores") {
    Vkm::OpenGLTest::requireContext();
    const std::array<GLenum, 18> formats = {
        GL_COMPRESSED_RED_RGTC1,
        GL_COMPRESSED_SIGNED_RED_RGTC1,
        GL_COMPRESSED_RG_RGTC2,
        GL_COMPRESSED_SIGNED_RG_RGTC2,
        GL_COMPRESSED_RGBA_BPTC_UNORM,
        GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM,
        GL_COMPRESSED_RGB_BPTC_SIGNED_FLOAT,
        GL_COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT,
        GL_COMPRESSED_R11_EAC,
        GL_COMPRESSED_SIGNED_R11_EAC,
        GL_COMPRESSED_RG11_EAC,
        GL_COMPRESSED_SIGNED_RG11_EAC,
        GL_COMPRESSED_RGB8_ETC2,
        GL_COMPRESSED_SRGB8_ETC2,
        GL_COMPRESSED_RGB8_PUNCHTHROUGH_ALPHA1_ETC2,
        GL_COMPRESSED_SRGB8_PUNCHTHROUGH_ALPHA1_ETC2,
        GL_COMPRESSED_RGBA8_ETC2_EAC,
        GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC,
    };
    StreamRing ring;
    for (const GLenum format : formats) {
        // Two blocks.
        Texture texture("texture", {GL_TEXTURE_2D, format, 8, 4});
        GLint stored = 0;
        glGetTextureLevelParameteriv(texture.id(), 0, GL_TEXTURE_COMPRESSED_IMAGE_SIZE, &stored);
        const size_t block = static_cast<size_t>(stored) / 2;
        std::vector<uint8_t> held(2 * block, 0);
        texture.uploadCompressed(0, held.data(), byteCount(held));

        const std::vector<uint8_t> given = bytesFrom(1, block);
        texture.uploadCompressedRegion({0, 0, {4, 0}, {4, 4}}, streamed(ring, given));
        std::copy(given.begin(), given.end(), held.begin() + static_cast<std::ptrdiff_t>(block));
        std::vector<uint8_t> read(2 * block);
        glGetCompressedTextureImage(texture.id(), 0, stored, read.data());
        CHECK(read == held);
    }
    CHECK(glGetError() == GL_NO_ERROR);
}

TEST("a copy between textures writes only the layers asked for, and a clear fills the whole level") {
    Vkm::OpenGLTest::requireContext();
    Texture from("from", {GL_TEXTURE_2D_ARRAY, GL_RGBA8, 2, 2, 3, 1});
    Texture to("to", {GL_TEXTURE_2D_ARRAY, GL_RGBA8, 2, 2, 3, 1});
    const std::vector<uint8_t> source = bytesFrom(1, 48);
    from.upload(0, GL_RGBA, GL_UNSIGNED_BYTE, source.data());
    const std::array<uint8_t, 4> gray = {99, 99, 99, 99};
    to.clear(0, GL_RGBA, GL_UNSIGNED_BYTE, gray.data());
    std::vector<uint8_t> held(48, 99);
    CHECK(texelsOf(to, 0) == held);

    to.copyFrom(from, 0, 0, 2, 1);
    std::copy(source.begin(), source.begin() + 16, held.begin() + 32);
    CHECK(texelsOf(to, 0) == held);
}

TEST("a copy between buffers writes only the bytes asked for, and a clear fills the whole buffer") {
    Vkm::OpenGLTest::requireContext();
    const std::vector<uint8_t> source = bytesFrom(1, 8);
    const Buffer from("from", 8, source.data());
    Buffer to("to", 8);
    const uint32_t zero = 0;
    to.clear(GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, &zero);
    to.copyFrom(from.span(2, 3), 4);
    std::vector<uint8_t> held(8);
    to.read(0, 8, held.data());
    CHECK(held == std::vector<uint8_t>{0, 0, 0, 0, 3, 4, 5, 0});

    const uint32_t filled = 0x01020304;
    to.clear(GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, &filled);
    uint32_t words[2] = {};
    to.read(0, sizeof(words), words);
    CHECK(words[0] == filled);
    CHECK(words[1] == filled);
}

TEST("a buffer or a stream refuses a range past its end, a null pointer or a copy over what it reads") {
    enum class Use { Write, Read, Span, Copy, CopySelf, Patch, WriteNull, ReadNull };
    const auto use = [](Use what, uint32_t from, uint32_t at) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            const std::array<uint8_t, 8> zeros = {};
            std::array<uint8_t, 8> bytes = zeros;
            const Buffer source("source", 8);
            Buffer buffer("buffer", 8);
            StreamRing   ring;
            DeviceStream stream("stream");
            stream.upload(ring, zeros.data(), 8);
            const uint32_t patch = 0x01010101;
            switch (what) {
                case Use::Write:     buffer.update(bytes.data(), 4, at); break;
                case Use::Read:      buffer.read(at, 4, bytes.data()); break;
                case Use::Span:      CHECK(static_cast<bool>(buffer.span(at, 4)) == (at <= 4)); break;
                case Use::Copy:      buffer.copyFrom(source.span(from, 4), at); break;
                case Use::CopySelf:  buffer.copyFrom(buffer.span(from, 4), at); break;
                case Use::Patch:     stream.patch(ring, at, &patch, 4); break;
                case Use::WriteNull: buffer.update(nullptr, 4, at); break;
                case Use::ReadNull:  buffer.read(at, 4, nullptr); break;
            }
            // The stream's buffer is longer than what it holds, so GL itself refuses no patch just past that.
            std::array<uint8_t, 8> streamed = {};
            glGetNamedBufferSubData(stream.span().buffer, 0, 8, streamed.data());
            CHECK((streamed != zeros) == (what == Use::Patch && at <= 4));
            CHECK(glGetError() == GL_NO_ERROR);
        });
    };
    Vkm::OpenGLTest::requireChildContext();
    REQUIRE(use(Use::Write, 0, 4) == Vkm::Test::Ended::Returned);
    REQUIRE(use(Use::Read, 0, 4) == Vkm::Test::Ended::Returned);
    REQUIRE(use(Use::Span, 0, 4) == Vkm::Test::Ended::Returned);
    REQUIRE(use(Use::Copy, 4, 4) == Vkm::Test::Ended::Returned);
    REQUIRE(use(Use::CopySelf, 0, 4) == Vkm::Test::Ended::Returned);
    REQUIRE(use(Use::CopySelf, 4, 0) == Vkm::Test::Ended::Returned);
    REQUIRE(use(Use::Patch, 0, 4) == Vkm::Test::Ended::Returned);
    CHECK(use(Use::CopySelf, 1, 4) == REFUSED);
    CHECK(use(Use::CopySelf, 4, 1) == REFUSED);
    CHECK(use(Use::Write, 0, 5) == REFUSED);
    CHECK(use(Use::Read, 0, 5) == REFUSED);
    CHECK(use(Use::Span, 0, 5) == REFUSED);
    CHECK(use(Use::Copy, 0, 5) == REFUSED);
    CHECK(use(Use::Patch, 0, 5) == REFUSED);
    // Adding the bytes to the offset wraps to a sum that would fit.
    CHECK(use(Use::Write, 0, 0xFFFFFFFEu) == REFUSED);
    CHECK(use(Use::Read, 0, 0xFFFFFFFEu) == REFUSED);
    CHECK(use(Use::Span, 0, 0xFFFFFFFEu) == REFUSED);
    CHECK(use(Use::Copy, 0, 0xFFFFFFFEu) == REFUSED);
    CHECK(use(Use::Patch, 0, 0xFFFFFFFEu) == REFUSED);
    // Past the end too, so a null that is not refused first would be logged as that.
    CHECK(use(Use::WriteNull, 0, 5) == REFUSED);
    CHECK(use(Use::ReadNull, 0, 5) == REFUSED);
    CHECK(Vkm::Test::countInLog("4 bytes at 5 overrun a 8 byte buffer") == 3);
    CHECK(Vkm::Test::countInLog("4 bytes at 4294967294 overrun a 8 byte buffer") == 3);
    CHECK(Vkm::Test::countInLog("4 bytes copied to 5 of a 8 byte buffer") == 1);
    CHECK(Vkm::Test::countInLog("4 bytes copied to 4294967294 of a 8 byte buffer") == 1);
    CHECK(Vkm::Test::countInLog("a buffer given no bytes to write") == 1);
    CHECK(Vkm::Test::countInLog("a buffer read into nothing") == 1);
    CHECK(Vkm::Test::countInLog("copied over themselves, from 1 to 4") == 1);
    CHECK(Vkm::Test::countInLog("copied over themselves, from 4 to 1") == 1);
    CHECK(Vkm::Test::countInLog("overrun a 8 byte span") == 2);
}

TEST("a write, a read, a copy or a bind of no bytes does nothing") {
    Vkm::OpenGLTest::requireContext();
    const std::array<uint32_t, 4> words = {1, 2, 3, 4};
    Buffer buffer("buffer", sizeof(words), words.data());
    bindRange(GL_UNIFORM_BUFFER, 2, buffer.span());
    bindRange(GL_UNIFORM_BUFFER, 2, {});
    buffer.update(nullptr, 0);
    buffer.copyFrom({});
    buffer.read(0, 0, nullptr);
    GLint bound = 0;
    glGetIntegeri_v(GL_UNIFORM_BUFFER_BINDING, 2, &bound);
    CHECK(static_cast<GLuint>(bound) == buffer.id());
    std::array<uint32_t, 4> kept = {};
    buffer.read(0, sizeof(kept), kept.data());
    CHECK(kept == words);
    CHECK(glGetError() == GL_NO_ERROR);
    CHECK(Vkm::Test::logText().empty());
}

TEST("an upload refuses a place that the texture does not have and bytes that do not fill it") {
    using Upload = std::function<void(Texture&)>;
    const auto use = [](const TextureShape& shape, const Upload& upload, bool lands) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            Texture texture("texture", shape);
            if (shape.format == GL_R8) {
                for (uint32_t level = 0; level < 2; ++level) texture.clear(level, GL_RED, GL_UNSIGNED_BYTE, nullptr);
            } else {
                fillCounting(texture);
            }
            const std::vector<std::vector<uint8_t>> before = chainOf(texture);
            upload(texture);
            CHECK((chainOf(texture) != before) == lands);
            CHECK(glGetError() == GL_NO_ERROR);
        });
    };
    // Which bytes are given of a buffer of ones.
    struct Given {
        uint32_t offset;
        uint32_t bytes;
        uint32_t rowLength;
    };
    const std::vector<uint8_t> ones(64, 1);
    const auto pixelsAt = [&ones](const TextureRegion& region, GLenum format, GLenum type, const Given& given) {
        return [=, &ones](Texture& into) {
            const Buffer buffer("ones", byteCount(ones), ones.data());
            into.uploadRegion(region, format, type, buffer.span(given.offset, given.bytes), given.rowLength);
        };
    };
    const auto redAt = [&pixelsAt](const TextureRegion& region) {
        return pixelsAt(region, GL_RED, GL_UNSIGNED_BYTE, {0, 16, region.size.x});
    };
    const auto blocksAt = [&ones](const TextureRegion& region, uint32_t bytes) {
        return [=, &ones](Texture& into) {
            const Buffer buffer("ones", byteCount(ones), ones.data());
            into.uploadCompressedRegion(region, buffer.span(0, bytes));
        };
    };
    const auto pixelsOf = [](uint32_t level, const void* given) {
        return [=](Texture& into) { into.upload(level, GL_RED, GL_UNSIGNED_BYTE, given); };
    };
    const auto blocksOf = [](uint32_t level, const void* given, uint32_t bytes) {
        return [=](Texture& into) { into.uploadCompressed(level, given, bytes); };
    };
    const TextureShape red = {GL_TEXTURE_2D, GL_R8, 4, 3, 1, 2};
    // The levels are 10x6 and 5x3.
    const TextureShape blocks = {GL_TEXTURE_2D_ARRAY, GL_COMPRESSED_RED_RGTC1, 10, 6, 2, 2};
    // {level, layer, offset, size}.
    const TextureRegion texel  = {0, 0, {0, 0}, {1, 1}};
    const TextureRegion square = {0, 0, {0, 0}, {2, 2}};
    const TextureRegion column = {0, 0, {0, 0}, {1, 3}};

    Vkm::OpenGLTest::requireChildContext();
    REQUIRE(use(red, redAt({0, 0, {2, 1}, {2, 2}}), true) == Vkm::Test::Ended::Returned);
    // The last row ends at its second texel, which is the fifth in all.
    REQUIRE(use(red, pixelsAt(square, GL_RED, GL_UNSIGNED_BYTE, {0, 5, 3}), true) == Vkm::Test::Ended::Returned);
    REQUIRE(use(red, pixelsAt(texel, GL_RED, GL_UNSIGNED_INT, {4, 4, 1}), true) == Vkm::Test::Ended::Returned);
    REQUIRE(use(red, pixelsOf(1, ones.data()), true) == Vkm::Test::Ended::Returned);
    REQUIRE(use(blocks, blocksAt({0, 1, {4, 4}, {4, 2}}, 8), true) == Vkm::Test::Ended::Returned);
    REQUIRE(use(blocks, blocksOf(1, ones.data(), 32), true) == Vkm::Test::Ended::Returned);

    struct Row {
        const char*  told;
        TextureShape shape;
        Upload       upload;
    };
    const Row rows[] = {
        {"a 2x1 rectangle at 3, 0 of a 4x3 level", red, redAt({0, 0, {3, 0}, {2, 1}})},
        {"a 1x2 rectangle at 0, 2 of a 4x3 level", red, redAt({0, 0, {0, 2}, {1, 2}})},
        {"a 2x1 rectangle at 4294967295, 0 of a 4x3 level", red, redAt({0, 0, {0xFFFFFFFFu, 0}, {2, 1}})},
        {"a 2x1 rectangle at 1, 0 of a 2x1 level", red, redAt({1, 0, {1, 0}, {2, 1}})},
        {"level 2 of a texture with 2 levels", red, redAt({2, 0, {0, 0}, {1, 1}})},
        {"layer 1 of a level with 1 layers", red, redAt({0, 1, {0, 0}, {1, 1}})},
        {"rows 1 texels apart read for a rectangle 2 wide", red, pixelsAt(square, GL_RED, GL_UNSIGNED_BYTE, {0, 16, 1})},
        {"4 bytes given for a 2x2 rectangle, whose rows 3 texels apart take 5", red, pixelsAt(square, GL_RED, GL_UNSIGNED_BYTE, {0, 4, 3})},
        // 32 bits cannot count the texels of two such rows.
        {"rows 2147483648 texels apart take 4294967297", red, pixelsAt(column, GL_RED, GL_UNSIGNED_BYTE, {0, 16, 0x80000000u})},
        {"1 bytes given for a 1x1 rectangle, whose rows 1 texels apart take 2", red, pixelsAt(texel, GL_RG, GL_UNSIGNED_BYTE, {0, 1, 1})},
        {"2 bytes given for a 1x1 rectangle, whose rows 1 texels apart take 3", red, pixelsAt(texel, GL_RGB, GL_UNSIGNED_BYTE, {0, 2, 1})},
        {"3 bytes given for a 1x1 rectangle, whose rows 1 texels apart take 4", red, pixelsAt(texel, GL_RGBA, GL_UNSIGNED_BYTE, {0, 3, 1})},
        {"1 bytes given for a 1x1 rectangle, whose rows 1 texels apart take 2", red, pixelsAt(texel, GL_RED, GL_HALF_FLOAT, {0, 1, 1})},
        {"3 bytes given for a 1x1 rectangle, whose rows 1 texels apart take 4", red, pixelsAt(texel, GL_RED, GL_FLOAT, {0, 3, 1})},
        {"3 bytes given for a 1x1 rectangle, whose rows 1 texels apart take 4", red, pixelsAt(texel, GL_RGB, GL_UNSIGNED_INT_10F_11F_11F_REV, {0, 3, 1})},
        {"given from byte 2 of a buffer, no multiple of the 4", red, pixelsAt(texel, GL_RED, GL_UNSIGNED_INT, {2, 4, 1})},
        // GL itself would take the pixels, and compress them.
        {"of 0x8dbb, which stores blocks", blocks, redAt({0, 0, {0, 0}, {4, 4}})},

        {"a 4x4 rectangle at 2, 0 of a 10x6 level, which is not whole blocks", blocks, blocksAt({0, 0, {2, 0}, {4, 4}}, 8)},
        {"a 4x4 rectangle at 0, 2 of a 10x6 level, which is not whole blocks", blocks, blocksAt({0, 0, {0, 2}, {4, 4}}, 8)},
        {"a 6x4 rectangle at 0, 0 of a 10x6 level, which is not whole blocks", blocks, blocksAt({0, 0, {0, 0}, {6, 4}}, 16)},
        {"a 4x3 rectangle at 0, 0 of a 10x6 level, which is not whole blocks", blocks, blocksAt({0, 0, {0, 0}, {4, 3}}, 8)},
        {"a 4x4 rectangle at 8, 0 of a 10x6 level", blocks, blocksAt({0, 0, {8, 0}, {4, 4}}, 8)},
        {"level 2 of a texture with 2 levels", blocks, blocksAt({2, 0, {0, 0}, {1, 1}}, 8)},
        {"layer 2 of a level with 2 layers", blocks, blocksAt({0, 2, {0, 0}, {4, 4}}, 8)},
        {"for a 10x6 rectangle, 1 deep, whose blocks take 48", blocks, blocksAt({0, 0, {0, 0}, {10, 6}}, 40)},
        {"for a 10x6 rectangle, 1 deep, whose blocks take 48", blocks, blocksAt({0, 0, {0, 0}, {10, 6}}, 56)},
        {"for a 5x3 rectangle, 2 deep, whose blocks take 32", blocks, blocksOf(1, ones.data(), 16)},
        {"of 0x8229, which stores none", red, blocksAt({0, 0, {0, 0}, {4, 3}}, 8)},
        {"of 0x8229, which stores none", red, blocksOf(0, ones.data(), 8)},

        {"level 2 of a texture with 2 levels", red, pixelsOf(2, ones.data())},
        {"level 2 of a texture with 2 levels", blocks, blocksOf(2, ones.data(), 8)},
        // Past the levels too, so a null that is not refused first would be logged as that.
        {"given no pixels to upload", red, pixelsOf(2, nullptr)},
        {"given no pixels to upload", blocks, blocksOf(2, nullptr, 8)},
    };
    for (const Row& row : rows) {
        std::printf("  %s\n", row.told);
        const int before = Vkm::Test::countInLog(row.told);
        CHECK(use(row.shape, row.upload, false) == REFUSED);
        CHECK(Vkm::Test::countInLog(row.told) == before + 1);
    }
}

TEST("a level or a layer that a texture does not have is refused, and what is attached stays so") {
    enum class Use { Clear, Copy, View, Image, Attach, AttachLayer, AttachEmpty, AttachNoSamples };
    // A view takes a count of levels in place of a layer.
    const auto use = [](Use what, uint32_t level, uint32_t layer) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            Texture array("array", {GL_TEXTURE_2D_ARRAY, GL_RGBA8, 2, 2, 2, 2});
            FrameBuffer  target("target");
            const GLenum point  = GL_COLOR_ATTACHMENT0;
            const bool fits     = level == 1 && layer == 1;
            const bool attaches = fits && (what == Use::Attach || what == Use::AttachLayer);
            {
                // When it is deleted it is detached again, unless a refused attach took its place in what the library remembers.
                const Texture first("first", {GL_TEXTURE_2D, GL_RGBA8, 2, 2});
                target.attach(point, first);
                switch (what) {
                    case Use::Clear:           array.clear(level, GL_RGBA, GL_UNSIGNED_BYTE, nullptr); break;
                    case Use::Copy:            array.copyFrom(array, level, layer, 0, 1); break;
                    case Use::View:            CHECK((TextureView("view", array, GL_RGBA8, level, layer).id() != 0) == fits); break;
                    case Use::Image:           array.bindImage(0, GL_READ_ONLY, level); break;
                    case Use::Attach:          target.attach(point, array, level); break;
                    case Use::AttachLayer:     target.attachLayer(point, array, level, layer); break;
                    case Use::AttachEmpty:     target.attach(point, Texture()); break;
                    case Use::AttachNoSamples: target.attach(point, MultisampleTexture()); break;
                }
                CHECK(attachedTo(target) == (attaches ? array.id() : first.id()));
            }
            CHECK(attachedTo(target) == (attaches ? array.id() : 0u));
            GLint image = 0;
            glGetIntegeri_v(GL_IMAGE_BINDING_NAME, 0, &image);
            CHECK((image != 0) == (what == Use::Image && fits));
            CHECK(glGetError() == GL_NO_ERROR);
        });
    };
    Vkm::OpenGLTest::requireChildContext();
    for (const Use what : {Use::Clear, Use::Copy, Use::View, Use::Image, Use::Attach, Use::AttachLayer}) {
        REQUIRE(use(what, 1, 1) == Vkm::Test::Ended::Returned);
        CHECK(use(what, 2, 0) == REFUSED);
    }
    CHECK(use(Use::Copy, 0, 2) == REFUSED);
    CHECK(use(Use::AttachLayer, 0, 2) == REFUSED);
    CHECK(use(Use::View, 0, 0) == REFUSED);
    CHECK(use(Use::View, 0, 3) == REFUSED);
    CHECK(use(Use::View, 1, 2) == REFUSED);
    CHECK(use(Use::View, 1, 0xFFFFFFFFu) == REFUSED);
    // GL would take an attach of no texture as a detach.
    CHECK(use(Use::AttachEmpty, 0, 0) == REFUSED);
    CHECK(use(Use::AttachNoSamples, 0, 0) == REFUSED);
    CHECK(Vkm::Test::countInLog("view 'view' of") == 5);
    // The view of level 2 is told in words that end alike.
    CHECK(Vkm::Test::countInLog("level 2 of a texture with 2 levels") == 4 + 1);
    CHECK(Vkm::Test::countInLog("level 2 copied between textures with 2 and 2 levels") == 1);
    CHECK(Vkm::Test::countInLog("1 layers copied from layer 2 of 2") == 1);
    CHECK(Vkm::Test::countInLog("layer 2 of a level with 2 layers") == 1);
    CHECK(Vkm::Test::countInLog("level 0 of a texture with 0 levels") == 1);
    CHECK(Vkm::Test::countInLog("given no texture at 0x8ce0") == 1);
}

TEST("a copy between textures refuses ones that do not match, and layers that do not exist or overlap") {
    using Use = std::function<void(Texture&)>;
    const auto use = [](const Use& refused) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            // The first layer is white, which a copy over itself that was not refused would write over the next one.
            Texture array("array", {GL_TEXTURE_2D_ARRAY, GL_RGBA8, 2, 2, 3, 2});
            std::array<uint8_t, 16> white = {};
            white.fill(255);
            array.clear(0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glTextureSubImage3D(array.id(), 0, 0, 0, 0, 2, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, white.data());
            refused(array);
            const std::vector<uint8_t> read = texelsOf(array, 0);
            CHECK(read[16] == 0u);
            CHECK(read[32] == 0u);
            CHECK(glGetError() == GL_NO_ERROR);
        });
    };
    const auto from = [](const TextureShape& shape) {
        return [shape](Texture& array) { array.copyFrom(Texture("from", shape), 0, 0, 1, 1); };
    };
    Vkm::OpenGLTest::requireChildContext();
    CHECK(use(from({GL_TEXTURE_2D_ARRAY, GL_RGBA16F, 2, 2, 3})) == REFUSED);
    CHECK(use(from({GL_TEXTURE_3D, GL_RGBA8, 2, 2, 2})) == REFUSED);
    CHECK(use(from({GL_TEXTURE_2D_ARRAY, GL_RGBA8, 2, 4, 3})) == REFUSED);
    CHECK(use([](Texture& array) {
        array.copyFrom(Texture("from", {GL_TEXTURE_2D_ARRAY, GL_RGBA8, 2, 2, 3, 1}), 1, 0, 1, 1);
    }) == REFUSED);
    CHECK(use([](Texture& array) {
        array.copyFrom(Texture("from", {GL_TEXTURE_2D_ARRAY, GL_RGBA8, 2, 2, 4}), 0, 0, 1, 3);
    }) == REFUSED);
    CHECK(use([](Texture& array) { array.copyFrom(array, 0, 0, 1, 2); }) == REFUSED);
    // Adding the count to the first layer wraps to a sum that would fit.
    CHECK(use([](Texture& array) { array.copyFrom(array, 0, 0xFFFFFFFFu, 1, 2); }) == REFUSED);
    const std::string into = ", to a 0x8c1a one of 0x8058, 2x2";
    CHECK(Vkm::Test::countInLog("a copy from a 0x8c1a texture of 0x881a, 2x2" + into) == 1);
    CHECK(Vkm::Test::countInLog("a copy from a 0x806f texture of 0x8058, 2x2" + into) == 1);
    CHECK(Vkm::Test::countInLog("a copy from a 0x8c1a texture of 0x8058, 2x4" + into) == 1);
    CHECK(Vkm::Test::countInLog("level 1 copied between textures with 1 and 2 levels") == 1);
    CHECK(Vkm::Test::countInLog("3 layers copied from layer 0 of 4 to layer 1 of 3") == 1);
    CHECK(Vkm::Test::countInLog("2 layers of texture") == 1);
    CHECK(Vkm::Test::countInLog("copied over themselves, from layer 0 to layer 1") == 1);
    CHECK(Vkm::Test::countInLog("2 layers copied from layer 4294967295 of 3") == 1);
}

TEST("an image is bound at the level asked for with every layer of it, whatever its access") {
    Vkm::OpenGLTest::requireContext();
    const Texture flat("flat", {GL_TEXTURE_2D, GL_RGBA8, 2, 2, 1, 2});
    const Texture array("array", {GL_TEXTURE_2D_ARRAY, GL_RGBA8, 2, 2, 3, 2});
    const auto bound = [](GLenum name) {
        GLint value = -1;
        glGetIntegeri_v(name, 0, &value);
        return value;
    };
    for (const Texture* texture : {&flat, &array}) {
        for (const GLenum access : {GL_READ_ONLY, GL_WRITE_ONLY, GL_READ_WRITE}) {
            glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA8);
            texture->bindImage(0, access, 1);
            CHECK(static_cast<GLuint>(bound(GL_IMAGE_BINDING_NAME)) == texture->id());
            CHECK(bound(GL_IMAGE_BINDING_LEVEL) == 1);
            CHECK(bound(GL_IMAGE_BINDING_LAYERED) == (texture == &array ? GL_TRUE : GL_FALSE));
            CHECK(static_cast<GLenum>(bound(GL_IMAGE_BINDING_ACCESS)) == access);
        }
    }
    CHECK(glGetError() == GL_NO_ERROR);
}
