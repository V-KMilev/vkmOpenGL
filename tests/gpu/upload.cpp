// What an upload, a copy or a clear leaves in a buffer, a block or a texture, and what is refused.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

#include "vkm_opengl/buffer/block.h"
#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/buffer/readback_buffer.h"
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

GLint attachedType(const FrameBuffer& framebuffer) {
    GLint type = -1;
    const GLenum asked = GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE;
    glGetNamedFramebufferAttachmentParameteriv(framebuffer.id(), GL_COLOR_ATTACHMENT0, asked, &type);
    return type;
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

TEST("a block sends a value only when it changed") {
    Vkm::OpenGLTest::requireContext();
    Block<Counted> block("counted");
    CHECK(block.buffer().id() == 0u);
    const Counted first  = {1, {2, 3, 4, 5}};
    const Counted second = {2, {6, 7, 8, 9}};

    block.send(first);
    REQUIRE(block.buffer().id() != 0u);
    CHECK(held(block).count == 1u);
    block.send(second);
    CHECK(held(block).count == 2u);
    CHECK(held(block).items[3] == 9u);

    // Written without the block's knowledge, so it does not send its last value again.
    glNamedBufferSubData(block.buffer().id(), 0, sizeof(first), &first);
    block.send(second);
    CHECK(held(block).count == 1u);
}

TEST("after a block sends a prefix, it still knows exactly what the GPU holds") {
    Vkm::OpenGLTest::requireContext();
    Block<Counted> block("counted");

    // The first send makes the buffer from the whole block.
    const Counted first = {1, {7, 8, 9, 10}};
    block.sendPrefix(first, sizeof(uint32_t) * 2);

    // Equals what the block's copy would hold if the first send had copied only its prefix.
    const Counted longer = {1, {7, 0, 0, 0}};
    block.sendPrefix(longer, sizeof(Counted));
    const Counted gpu = held(block);
    CHECK(gpu.count == 1u);
    CHECK(gpu.items[1] == 0u);
    CHECK(gpu.items[3] == 0u);
}

TEST("sending a prefix of a block ignores a change past the prefix") {
    Vkm::OpenGLTest::requireContext();
    Block<Counted> block("counted");
    const Counted first = {1, {7, 8, 9, 10}};
    block.sendPrefix(first, sizeof(uint32_t) * 2);

    // Written without the block's knowledge, so the next value shows only if it is sent.
    const Counted behind = {5, {5, 5, 5, 5}};
    glNamedBufferSubData(block.buffer().id(), 0, sizeof(behind), &behind);
    const Counted pastPrefix = {1, {7, 0, 0, 0}};
    block.sendPrefix(pastPrefix, sizeof(uint32_t) * 2);
    CHECK(held(block).count == 5u);
}

TEST("a block binds nothing until its first send") {
    Vkm::OpenGLTest::requireContext();
    const Block<Counted> sent = [] {
        Block<Counted> block("sent");
        block.send(Counted{});
        return block;
    }();
    const Block<Counted> unsent("unsent");
    sent.bind(GL_UNIFORM_BUFFER, 3);
    unsent.bind(GL_UNIFORM_BUFFER, 4);
    GLint bound = -1;
    glGetIntegeri_v(GL_UNIFORM_BUFFER_BINDING, 3, &bound);
    CHECK(static_cast<GLuint>(bound) == sent.buffer().id());
    glGetIntegeri_v(GL_UNIFORM_BUFFER_BINDING, 4, &bound);
    CHECK(bound == 0);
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
}

TEST("uploading a rectangle changes only the texels inside it") {
    Vkm::OpenGLTest::requireContext();
    Texture texture("texture", {GL_TEXTURE_2D, GL_R8, 5, 4, 1, 2});
    const std::vector<uint8_t> before = bytesFrom(1, 20);
    const uint8_t below = 50;
    texture.upload(0, GL_RED, GL_UNSIGNED_BYTE, before.data());
    texture.clear(1, GL_RED, GL_UNSIGNED_BYTE, &below);

    StreamRing ring;
    TextureRegion square;
    square.offset = {1, 1};
    square.size   = {2, 2};
    texture.uploadRegion(square, GL_RED, GL_UNSIGNED_BYTE, streamed(ring, {101, 102, 103, 104}), 2);
    const std::vector<uint8_t> held = {
        1,  2,   3,   4,  5,
        6,  101, 102, 9,  10,
        11, 103, 104, 14, 15,
        16, 17,  18,  19, 20,
    };
    CHECK(texelsOf(texture, 0, GL_RED) == held);
    CHECK(texelsOf(texture, 1, GL_RED) == std::vector<uint8_t>(4, below));
}

TEST("a rectangle can be uploaded out of a wider image, and the next upload is not affected") {
    Vkm::OpenGLTest::requireContext();
    // What the level should end up with. With GL's own alignment of 4, each row would be read one byte longer.
    const std::vector<uint8_t> image = bytesFrom(1, 7 * 4);
    const Buffer held("image", byteCount(image), image.data());
    Texture texture("texture", {GL_TEXTURE_2D, GL_R8, 7, 4});
    texture.clear(0, GL_RED, GL_UNSIGNED_BYTE, nullptr);

    TextureRegion part;
    part.offset = {2, 1};
    part.size   = {3, 2};
    // From the rectangle's first texel to its last, and no further.
    texture.uploadRegion(part, GL_RED, GL_UNSIGNED_BYTE, held.span(7 + 2, 7 + 3), 7);
    const std::vector<uint8_t> shown = {
        0, 0, 0,  0,  0,  0, 0,
        0, 0, 10, 11, 12, 0, 0,
        0, 0, 17, 18, 19, 0, 0,
        0, 0, 0,  0,  0,  0, 0,
    };
    CHECK(texelsOf(texture, 0, GL_RED) == shown);

    // Read seven apart, as the rectangle's rows were, they would be 1, 2, 3, then 8, 9, 10.
    Texture narrow("narrow", {GL_TEXTURE_2D, GL_R8, 3, 3});
    narrow.upload(0, GL_RED, GL_UNSIGNED_BYTE, image.data());
    CHECK(texelsOf(narrow, 0, GL_RED) == bytesFrom(1, 9));
}

TEST("a rectangle uploaded to one layer, face or slice changes only that one") {
    Vkm::OpenGLTest::requireContext();
    Texture layers("layers", {GL_TEXTURE_2D_ARRAY, GL_R8, 2, 2, 3});
    Texture cube("cube", {GL_TEXTURE_CUBE_MAP, GL_R8, 2, 2});
    Texture cubes("cubes", {GL_TEXTURE_CUBE_MAP_ARRAY, GL_R8, 2, 2, 2});
    Texture volume("volume", {GL_TEXTURE_3D, GL_R8, 2, 2, 4});
    const uint8_t texel = 9;
    StreamRing ring;
    for (Texture* texture : {&layers, &cube, &cubes, &volume}) {
        texture->clear(0, GL_RED, GL_UNSIGNED_BYTE, nullptr);
        // Neither the first layer nor the last.
        TextureRegion second;
        second.layer  = texture->layers(0) - 2;
        second.offset = {1, 0};
        second.size   = {1, 1};
        texture->uploadRegion(second, GL_RED, GL_UNSIGNED_BYTE, streamed(ring, {texel}), 1);
        std::vector<uint8_t> held(size_t{4} * texture->layers(0), 0);
        held[size_t{4} * second.layer + 1] = texel;
        CHECK(texelsOf(*texture, 0, GL_RED) == held);
    }
}

TEST("a rectangle at the edge of a level lands in its place") {
    Vkm::OpenGLTest::requireContext();
    Texture texture("texture", {GL_TEXTURE_2D, GL_R8, 4, 3, 1, 3});
    texture.clear(0, GL_RED, GL_UNSIGNED_BYTE, nullptr);
    StreamRing ring;
    TextureRegion first;
    first.size = {1, 1};
    TextureRegion end;
    end.offset = {2, 2};
    end.size   = {2, 1};
    texture.uploadRegion(first, GL_RED, GL_UNSIGNED_BYTE, streamed(ring, {1}), 1);
    texture.uploadRegion(end, GL_RED, GL_UNSIGNED_BYTE, streamed(ring, {1, 2}), 2);
    CHECK(texelsOf(texture, 0, GL_RED) == std::vector<uint8_t>{1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 2});

    // The image is one texel wider than the rectangle.
    TextureRegion whole;
    whole.size = {4, 3};
    texture.uploadRegion(whole, GL_RED, GL_UNSIGNED_BYTE, streamed(ring, bytesFrom(1, 5 * 3)), 5);
    CHECK(texelsOf(texture, 0, GL_RED) == std::vector<uint8_t>{1, 2, 3, 4, 6, 7, 8, 9, 11, 12, 13, 14});

    const uint8_t value = 7;
    TextureRegion last;
    last.level = 2;
    last.size  = {1, 1};
    texture.uploadRegion(last, GL_RED, GL_UNSIGNED_BYTE, streamed(ring, {value}), 1);
    CHECK(texelsOf(texture, 2, GL_RED) == std::vector<uint8_t>{value});
}

TEST("generateMipmaps() fills the next level with the average of level 0") {
    Vkm::OpenGLTest::requireContext();
    Texture texture("chain", {GL_TEXTURE_2D, GL_RGBA8, 2, 2, 1, 2});
    const std::array<uint8_t, 16> pixels = {0, 0, 0, 0, 200, 200, 200, 200, 0, 0, 0, 0, 200, 200, 200, 200};
    texture.upload(0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    texture.generateMipmaps();
    const std::vector<uint8_t> top = texelsOf(texture, 1);
    // GL may store either of the two steps next to the value it computes.
    CHECK(top[0] >= 99);
    CHECK(top[0] <= 101);
}

TEST("a compressed upload fills a level with its blocks") {
    Vkm::OpenGLTest::requireContext();
    // Endpoint 0 is red 255, and every index is 0.
    const std::array<uint8_t, 8> block = {255, 0, 0, 0, 0, 0, 0, 0};
    Texture texture("blocks", {GL_TEXTURE_2D, GL_COMPRESSED_RED_RGTC1, 4, 4});
    texture.uploadCompressed(0, block.data(), sizeof(block));
    std::array<uint8_t, 16> red = {};
    glGetTextureImage(texture.id(), 0, GL_RED, GL_UNSIGNED_BYTE, sizeof(red), red.data());
    CHECK(red[0] == 255);
    CHECK(red[15] == 255);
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

TEST("a rectangle of compressed blocks changes only its own texels, also at a level's edges") {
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
    }
    CHECK(glGetError() == GL_NO_ERROR);
}

TEST("a rectangle of compressed blocks changes only the layer or the face it is for") {
    Vkm::OpenGLTest::requireContext();
    for (const GLenum format : {GL_COMPRESSED_RED_RGTC1, GL_COMPRESSED_RG_RGTC2}) {
        Texture flat("flat", {GL_TEXTURE_2D, format, 8, 8});
        Texture cube("cube", {GL_TEXTURE_CUBE_MAP, format, 8, 8});
        Texture cubes("cubes", {GL_TEXTURE_CUBE_MAP_ARRAY, format, 8, 8, 2});
        fillCounting(flat);
        fillCounting(cube);
        fillCounting(cubes);
        checkBlocksUploaded(flat, {0, 0, {4, 0}, {4, 4}});
        checkBlocksUploaded(cube, {0, 4, {4, 0}, {4, 4}});
        checkBlocksUploaded(cubes, {0, 10, {4, 0}, {4, 4}});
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

TEST("uploading a rectangle of no texels or from an empty span does nothing") {
    Vkm::OpenGLTest::requireContext();
    StreamRing ring;
    const TextureRegion all = {0, 0, {0, 0}, {8, 8}};
    // No rows, then no columns. The span of one byte is too short for even one row.
    const std::array<TextureRegion, 2> none = {{{0, 0, {4, 4}, {4, 0}}, {0, 0, {4, 4}, {0, 4}}}};

    Texture texels("texels", {GL_TEXTURE_2D, GL_R8, 8, 8});
    texels.upload(0, GL_RED, GL_UNSIGNED_BYTE, bytesFrom(1, 64).data());
    for (const TextureRegion& region : none) {
        texels.uploadRegion(region, GL_RED, GL_UNSIGNED_BYTE, streamed(ring, {9}), 8);
    }
    texels.uploadRegion(all, GL_RED, GL_UNSIGNED_BYTE, {}, 8);
    CHECK(texelsOf(texels, 0, GL_RED) == bytesFrom(1, 64));

    Texture blocks("blocks", {GL_TEXTURE_2D, GL_COMPRESSED_RED_RGTC1, 8, 8});
    fillCounting(blocks);
    const std::vector<uint8_t> held = texelsOf(blocks, 0);
    blocks.uploadCompressedRegion(all, {});
    CHECK(texelsOf(blocks, 0) == held);
    CHECK(glGetError() == GL_NO_ERROR);
    CHECK(Vkm::Test::logText().empty());
}

TEST("a copy between textures writes only the layers asked for") {
    Vkm::OpenGLTest::requireContext();
    Texture from("from", {GL_TEXTURE_2D_ARRAY, GL_RGBA8, 2, 2, 3, 1});
    Texture to("to", {GL_TEXTURE_2D_ARRAY, GL_RGBA8, 2, 2, 3, 1});
    const std::vector<uint8_t> source = bytesFrom(1, 48);
    const std::vector<uint8_t> zeros(48, 0);
    from.upload(0, GL_RGBA, GL_UNSIGNED_BYTE, source.data());
    to.upload(0, GL_RGBA, GL_UNSIGNED_BYTE, zeros.data());

    to.copyFrom(from, 0, 0, 2, 1);
    const std::vector<uint8_t> held = texelsOf(to, 0);
    CHECK(std::vector<uint8_t>(held.begin(), held.begin() + 32) == std::vector<uint8_t>(32, 0));
    CHECK(std::vector<uint8_t>(held.begin() + 32, held.end()) == std::vector<uint8_t>(
        source.begin(),
        source.begin() + 16
    ));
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

TEST("a block refuses a prefix longer than itself and sends nothing") {
    Vkm::OpenGLTest::requireChildContext();
    const Vkm::Test::Ended ended = Vkm::Test::inChild([] {
        Vkm::OpenGLTest::requireContext();
        Block<Counted> block("block");
        block.send(Counted{1, {1, 2, 3, 4}});
        block.sendPrefix(Counted{2, {5, 6, 7, 8}}, sizeof(Counted) + 1);
        const Counted counted = held(block);
        CHECK(counted.count == 1u);
        CHECK(counted.items[3] == 4u);
        block.sendPrefix(Counted{2, {5, 6, 7, 8}}, sizeof(Counted));
        CHECK(held(block).count == 2u);
    });
    CHECK(ended == REFUSED);
    CHECK(Vkm::Test::countInLog("21 bytes read of a 20 byte block") == 1);
}

TEST("a buffer refuses a range past its end, a null pointer or a copy over what it reads") {
    enum class Use { Write, Read, Span, Copy, CopySelf, WriteNull, ReadNull, ClearNone };
    const auto use = [](Use what, uint32_t from, uint32_t at) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            std::array<uint8_t, 8> bytes = {};
            const Buffer source("source", 8);
            Buffer buffer("buffer", 8);
            switch (what) {
                case Use::Write:     buffer.update(bytes.data(), 4, at); break;
                case Use::Read:      buffer.read(at, 4, bytes.data()); break;
                case Use::Span:      CHECK(static_cast<bool>(buffer.span(at, 4)) == (at <= 4)); break;
                case Use::Copy:      buffer.copyFrom(source.span(from, 4), at); break;
                case Use::CopySelf:  buffer.copyFrom(buffer.span(from, 4), at); break;
                case Use::WriteNull: buffer.update(nullptr, 4, at); break;
                case Use::ReadNull:  buffer.read(at, 4, nullptr); break;
                case Use::ClearNone: Buffer().clear(GL_R8UI, GL_RED_INTEGER, GL_UNSIGNED_BYTE, &bytes); break;
            }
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
    CHECK(use(Use::CopySelf, 1, 4) == REFUSED);
    CHECK(use(Use::CopySelf, 4, 1) == REFUSED);
    CHECK(use(Use::ClearNone, 0, 0) == REFUSED);
    CHECK(use(Use::Write, 0, 5) == REFUSED);
    CHECK(use(Use::Read, 0, 5) == REFUSED);
    CHECK(use(Use::Span, 0, 5) == REFUSED);
    CHECK(use(Use::Copy, 0, 5) == REFUSED);
    // Adding the bytes to the offset wraps to a sum that would fit.
    CHECK(use(Use::Write, 0, 0xFFFFFFFEu) == REFUSED);
    CHECK(use(Use::Read, 0, 0xFFFFFFFEu) == REFUSED);
    CHECK(use(Use::Span, 0, 0xFFFFFFFEu) == REFUSED);
    CHECK(use(Use::Copy, 0, 0xFFFFFFFEu) == REFUSED);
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
    CHECK(Vkm::Test::countInLog("clear on a buffer holding no name") == 1);
}

TEST("a buffer made without GL_DYNAMIC_STORAGE_BIT refuses an update and keeps its bytes, after a move too") {
    const auto update = [](GLbitfield storage) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            const uint32_t before = 7;
            const uint32_t after  = 8;
            Buffer made("made", sizeof(before), &before, storage);
            Buffer moved(std::move(made));
            Buffer buffer;
            buffer = std::move(moved);
            buffer.update(&after, sizeof(after));
            uint32_t held = 0;
            buffer.read(0, sizeof(held), &held);
            CHECK(held == (storage == 0 ? before : after));
            CHECK(glGetError() == GL_NO_ERROR);
        });
    };
    Vkm::OpenGLTest::requireChildContext();
    REQUIRE(update(GL_DYNAMIC_STORAGE_BIT) == Vkm::Test::Ended::Returned);
    CHECK(update(0) == REFUSED);
    CHECK(Vkm::Test::countInLog("which was made without GL_DYNAMIC_STORAGE_BIT") == 1);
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

TEST("an upload refuses null pixels or a level that the texture does not have") {
    const auto upload = [](uint32_t level, bool pixels, bool compressed) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            const std::array<uint8_t, 64> bytes = {};
            Texture texture("target", {GL_TEXTURE_2D, GL_RGBA8, 2, 2, 1, 2});
            const void* given = pixels ? bytes.data() : nullptr;
            if (compressed) texture.uploadCompressed(level, given, 16);
            else            texture.upload(level, GL_RGBA, GL_UNSIGNED_BYTE, given);
            CHECK(glGetError() == GL_NO_ERROR);
        });
    };
    Vkm::OpenGLTest::requireChildContext();
    REQUIRE(upload(1, true, false) == Vkm::Test::Ended::Returned);
    // Past the levels too, so a null that is not refused first would be logged as that.
    CHECK(upload(2, false, false) == REFUSED);
    CHECK(upload(2, false, true) == REFUSED);
    CHECK(upload(2, true, false) == REFUSED);
    CHECK(upload(2, true, true) == REFUSED);
    CHECK(Vkm::Test::countInLog("given no pixels to upload") == 2);
    CHECK(Vkm::Test::countInLog("level 2 of a texture with 2 levels") == 2);
}

TEST("uploadRegion() refuses a rectangle that does not fit or bytes that do not match it") {
    using Use = std::function<void(Texture&)>;
    const auto use = [](const Use& upload, bool lands) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            Texture texture("texture", {GL_TEXTURE_2D, GL_R8, 4, 3, 1, 2});
            texture.clear(0, GL_RED, GL_UNSIGNED_BYTE, nullptr);
            texture.clear(1, GL_RED, GL_UNSIGNED_BYTE, nullptr);
            upload(texture);
            const bool kept = texelsOf(texture, 0, GL_RED) == std::vector<uint8_t>(12, 0)
                && texelsOf(texture, 1, GL_RED) == std::vector<uint8_t>(2, 0);
            CHECK(kept != lands);
            CHECK(glGetError() == GL_NO_ERROR);
        });
    };
    // Which bytes are given of a buffer of sixteen ones.
    struct Given {
        uint32_t offset;
        uint32_t bytes;
        uint32_t rowLength;
    };
    const auto from = [](const TextureRegion& region, GLenum format, GLenum type, const Given& given) {
        return [=](Texture& into) {
            const Buffer ones("ones", 16, std::vector<uint8_t>(16, 1).data());
            into.uploadRegion(region, format, type, ones.span(given.offset, given.bytes), given.rowLength);
        };
    };
    const auto ofOnes = [&from](const TextureRegion& region) {
        return from(region, GL_RED, GL_UNSIGNED_BYTE, {0, 16, region.size.x});
    };
    const TextureRegion texel  = {0, 0, {0, 0}, {1, 1}};
    const TextureRegion square = {0, 0, {0, 0}, {2, 2}};
    Vkm::OpenGLTest::requireChildContext();
    // {level, layer, offset, size}.
    REQUIRE(use(ofOnes({0, 0, {2, 1}, {2, 2}}), true) == Vkm::Test::Ended::Returned);
    CHECK(use(ofOnes({0, 0, {3, 0}, {2, 1}}), false) == REFUSED);
    CHECK(use(ofOnes({0, 0, {0, 2}, {1, 2}}), false) == REFUSED);
    CHECK(use(ofOnes({0, 0, {0xFFFFFFFFu, 0}, {2, 1}}), false) == REFUSED);
    CHECK(use(ofOnes({1, 0, {1, 0}, {2, 1}}), false) == REFUSED);
    CHECK(use(ofOnes({2, 0, {0, 0}, {1, 1}}), false) == REFUSED);
    CHECK(use(ofOnes({0, 1, {0, 0}, {1, 1}}), false) == REFUSED);
    CHECK(use(from(square, GL_RED, GL_UNSIGNED_BYTE, {0, 16, 1}), false) == REFUSED);
    // The last row ends at its second texel, which is the fifth in all.
    REQUIRE(use(from(square, GL_RED, GL_UNSIGNED_BYTE, {0, 5, 3}), true) == Vkm::Test::Ended::Returned);
    CHECK(use(from(square, GL_RED, GL_UNSIGNED_BYTE, {0, 4, 3}), false) == REFUSED);
    // 32 bits cannot count the texels of two such rows.
    const TextureRegion column = {0, 0, {0, 0}, {1, 3}};
    CHECK(use(from(column, GL_RED, GL_UNSIGNED_BYTE, {0, 16, 0x80000000u}), false) == REFUSED);
    // Each span is one byte short of a texel.
    CHECK(use(from(texel, GL_RG, GL_UNSIGNED_BYTE, {0, 1, 1}), false) == REFUSED);
    CHECK(use(from(texel, GL_RGB, GL_UNSIGNED_BYTE, {0, 2, 1}), false) == REFUSED);
    CHECK(use(from(texel, GL_RGBA, GL_UNSIGNED_BYTE, {0, 3, 1}), false) == REFUSED);
    CHECK(use(from(texel, GL_RED, GL_HALF_FLOAT, {0, 1, 1}), false) == REFUSED);
    CHECK(use(from(texel, GL_RED, GL_FLOAT, {0, 3, 1}), false) == REFUSED);
    CHECK(use(from(texel, GL_RGB, GL_UNSIGNED_INT_10F_11F_11F_REV, {0, 3, 1}), false) == REFUSED);
    REQUIRE(use(from(texel, GL_RED, GL_UNSIGNED_INT, {4, 4, 1}), true) == Vkm::Test::Ended::Returned);
    CHECK(use(from(texel, GL_RED, GL_UNSIGNED_INT, {2, 4, 1}), false) == REFUSED);
    // GL itself would take the pixels, and compress them.
    CHECK(use([&](Texture&) {
        Texture blocks("blocks", {GL_TEXTURE_2D, GL_COMPRESSED_RED_RGTC1, 4, 4});
        const std::array<uint8_t, 8> block = {};
        blocks.uploadCompressed(0, block.data(), sizeof(block));
        from({0, 0, {0, 0}, {4, 4}}, GL_RED, GL_UNSIGNED_BYTE, {0, 16, 4})(blocks);
        std::array<uint8_t, 16> red = {};
        glGetTextureImage(blocks.id(), 0, GL_RED, GL_UNSIGNED_BYTE, sizeof(red), red.data());
        CHECK(red == std::array<uint8_t, 16>{});
    }, false) == REFUSED);
    CHECK(Vkm::Test::countInLog("a 2x1 rectangle at 3, 0 of a 4x3 level") == 1);
    CHECK(Vkm::Test::countInLog("a 1x2 rectangle at 0, 2 of a 4x3 level") == 1);
    CHECK(Vkm::Test::countInLog("a 2x1 rectangle at 4294967295, 0 of a 4x3 level") == 1);
    CHECK(Vkm::Test::countInLog("a 2x1 rectangle at 1, 0 of a 2x1 level") == 1);
    CHECK(Vkm::Test::countInLog("level 2 of a texture with 2 levels") == 1);
    CHECK(Vkm::Test::countInLog("layer 1 of a level with 1 layers") == 1);
    CHECK(Vkm::Test::countInLog("rows 1 texels apart read for a rectangle 2 wide") == 1);
    CHECK(Vkm::Test::countInLog("4 bytes given for a 2x2 rectangle, whose rows 3 texels apart take 5") == 1);
    CHECK(Vkm::Test::countInLog("rows 2147483648 texels apart take 4294967297") == 1);
    CHECK(Vkm::Test::countInLog("given for a 1x1 rectangle") == 6);
    CHECK(Vkm::Test::countInLog("given from byte 2 of a buffer, no multiple of the 4") == 1);
    CHECK(Vkm::Test::countInLog("of 0x8dbb, which stores blocks") == 1);
}

TEST("a compressed upload refuses parts of blocks, a wrong number of bytes or a missing level") {
    using Use = std::function<void(Texture&)>;
    const auto use = [](const Use& upload, bool lands) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            // The levels are 10x6 and 5x3.
            Texture texture("texture", {GL_TEXTURE_2D_ARRAY, GL_COMPRESSED_RED_RGTC1, 10, 6, 2, 2});
            fillCounting(texture);
            const std::vector<std::vector<uint8_t>> before = chainOf(texture);
            upload(texture);
            CHECK((chainOf(texture) == before) != lands);
            CHECK(glGetError() == GL_NO_ERROR);
        });
    };
    const std::vector<uint8_t> blocks = solidBlocks(GL_COMPRESSED_RED_RGTC1, 100, 64);
    const auto ofBytes = [&blocks](const TextureRegion& region, uint32_t bytes) {
        return [&blocks, region, bytes](Texture& into) {
            const Buffer given("given", byteCount(blocks), blocks.data());
            into.uploadCompressedRegion(region, given.span(0, bytes));
        };
    };
    const auto levelOf = [&blocks](uint32_t bytes) {
        const uint8_t* given = blocks.data();
        return [=](Texture& into) { into.uploadCompressed(1, given, bytes); };
    };
    Vkm::OpenGLTest::requireChildContext();
    // {level, layer, offset, size}, and then the bytes given.
    REQUIRE(use(ofBytes({0, 1, {4, 4}, {4, 2}}, 8), true) == Vkm::Test::Ended::Returned);
    REQUIRE(use(levelOf(32), true) == Vkm::Test::Ended::Returned);
    CHECK(use(ofBytes({0, 0, {2, 0}, {4, 4}}, 8), false) == REFUSED);
    CHECK(use(ofBytes({0, 0, {0, 2}, {4, 4}}, 8), false) == REFUSED);
    CHECK(use(ofBytes({0, 0, {0, 0}, {6, 4}}, 16), false) == REFUSED);
    CHECK(use(ofBytes({0, 0, {0, 0}, {4, 3}}, 8), false) == REFUSED);
    CHECK(use(ofBytes({0, 0, {8, 0}, {4, 4}}, 8), false) == REFUSED);
    CHECK(use(ofBytes({2, 0, {0, 0}, {1, 1}}, 8), false) == REFUSED);
    CHECK(use(ofBytes({0, 2, {0, 0}, {4, 4}}, 8), false) == REFUSED);
    CHECK(use(ofBytes({0, 0, {0, 0}, {10, 6}}, 40), false) == REFUSED);
    CHECK(use(ofBytes({0, 0, {0, 0}, {10, 6}}, 56), false) == REFUSED);
    CHECK(use(levelOf(16), false) == REFUSED);
    for (const bool whole : {false, true}) {
        CHECK(use([&](Texture&) {
            Texture texels("texels", {GL_TEXTURE_2D, GL_R8, 4, 4});
            texels.clear(0, GL_RED, GL_UNSIGNED_BYTE, nullptr);
            if (whole) texels.uploadCompressed(0, blocks.data(), 8);
            else       ofBytes({0, 0, {0, 0}, {4, 4}}, 8)(texels);
            CHECK(texelsOf(texels, 0, GL_RED) == std::vector<uint8_t>(16, 0));
        }, false) == REFUSED);
    }
    CHECK(Vkm::Test::countInLog("a 4x4 rectangle at 2, 0 of a 10x6 level, which is not whole blocks") == 1);
    CHECK(Vkm::Test::countInLog("a 4x4 rectangle at 0, 2 of a 10x6 level, which is not whole blocks") == 1);
    CHECK(Vkm::Test::countInLog("a 6x4 rectangle at 0, 0 of a 10x6 level, which is not whole blocks") == 1);
    CHECK(Vkm::Test::countInLog("a 4x3 rectangle at 0, 0 of a 10x6 level, which is not whole blocks") == 1);
    CHECK(Vkm::Test::countInLog("a 4x4 rectangle at 8, 0 of a 10x6 level") == 1);
    CHECK(Vkm::Test::countInLog("which is not whole blocks") == 4);
    CHECK(Vkm::Test::countInLog("level 2 of a texture with 2 levels") == 1);
    CHECK(Vkm::Test::countInLog("layer 2 of a level with 2 layers") == 1);
    CHECK(Vkm::Test::countInLog("for a 10x6 rectangle, 1 deep, whose blocks take 48") == 2);
    CHECK(Vkm::Test::countInLog("for a 5x3 rectangle, 2 deep, whose blocks take 32") == 1);
    CHECK(Vkm::Test::countInLog("of 0x8229, which stores none") == 2);
}

TEST("a clear, a copy, an image or an attachment refuses a level or a layer that does not exist") {
    enum class Use { Clear, Copy, Image, Attach, AttachLayer };
    const auto use = [](Use what, uint32_t level, uint32_t layer) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            Texture array("array", {GL_TEXTURE_2D_ARRAY, GL_RGBA8, 2, 2, 2, 2});
            const uint32_t zero = 0;
            FrameBuffer  target("target");
            const GLenum point = GL_COLOR_ATTACHMENT0;
            {
                // When it is deleted it is detached again, unless a refused attach took its place in what the library remembers.
                const Texture first("first", {GL_TEXTURE_2D, GL_RGBA8, 2, 2});
                target.attach(point, first);
                switch (what) {
                    case Use::Clear:       array.clear(level, GL_RGBA, GL_UNSIGNED_BYTE, &zero); break;
                    case Use::Copy:        array.copyFrom(array, level, layer, 0, 1); break;
                    case Use::Image:       array.bindImage(0, GL_READ_ONLY, level); break;
                    case Use::Attach:      target.attach(point, array, level); break;
                    case Use::AttachLayer: target.attachLayer(point, array, level, layer); break;
                }
            }
            CHECK(glGetError() == GL_NO_ERROR);
            const bool fits = level < 2 && layer < 2;
            GLint image     = 0;
            glGetIntegeri_v(GL_IMAGE_BINDING_NAME, 0, &image);
            CHECK((image != 0) == (what == Use::Image && fits));
            GLint held = GL_NONE;
            const GLenum kind = GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE;
            glGetNamedFramebufferAttachmentParameteriv(target.id(), point, kind, &held);
            const bool attaches = what == Use::Attach || what == Use::AttachLayer;
            CHECK(held == (attaches && fits ? GL_TEXTURE : GL_NONE));
        });
    };
    Vkm::OpenGLTest::requireChildContext();
    for (const Use what : {Use::Clear, Use::Copy, Use::Image, Use::Attach, Use::AttachLayer}) {
        REQUIRE(use(what, 1, 1) == Vkm::Test::Ended::Returned);
        CHECK(use(what, 2, 0) == REFUSED);
    }
    CHECK(use(Use::Copy, 0, 2) == REFUSED);
    CHECK(use(Use::AttachLayer, 0, 2) == REFUSED);
    CHECK(Vkm::Test::countInLog("level 2 of a texture with 2 levels") == 4);
    CHECK(Vkm::Test::countInLog("level 2 copied between textures with 2 and 2 levels") == 1);
    CHECK(Vkm::Test::countInLog("1 layers copied from layer 2 of 2") == 1);
    CHECK(Vkm::Test::countInLog("layer 2 of a level with 2 layers") == 1);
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

TEST("an image is bound at the level asked for, whatever its access") {
    Vkm::OpenGLTest::requireContext();
    const Texture texture("texture", {GL_TEXTURE_2D, GL_RGBA8, 2, 2, 1, 2});
    for (const GLenum access : {GL_READ_ONLY, GL_WRITE_ONLY, GL_READ_WRITE}) {
        glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA8);
        texture.bindImage(0, access, 1);
        GLint bound = 0;
        GLint level = -1;
        GLint held  = 0;
        glGetIntegeri_v(GL_IMAGE_BINDING_NAME, 0, &bound);
        glGetIntegeri_v(GL_IMAGE_BINDING_LEVEL, 0, &level);
        glGetIntegeri_v(GL_IMAGE_BINDING_ACCESS, 0, &held);
        CHECK(static_cast<GLuint>(bound) == texture.id());
        CHECK(level == 1);
        CHECK(static_cast<GLenum>(held) == access);
    }
    CHECK(glGetError() == GL_NO_ERROR);
}

TEST("an image is not bound for an access that OpenGL does not have") {
    Vkm::OpenGLTest::requireChildContext();
    const Vkm::Test::Ended ended = Vkm::Test::inChild([] {
        Vkm::OpenGLTest::requireContext();
        const Texture texture("texture", {GL_TEXTURE_2D, GL_RGBA8, 2, 2});
        texture.bindImage(0, GL_TEXTURE_2D);
        GLint bound = -1;
        glGetIntegeri_v(GL_IMAGE_BINDING_NAME, 0, &bound);
        CHECK(bound == 0);
        CHECK(glGetError() == GL_NO_ERROR);
    });
    CHECK(ended == REFUSED);
    CHECK(Vkm::Test::countInLog("an image bound for access 0xde1") == 1);
}

TEST("an empty texture refuses to be filled from a buffer, attached or captured") {
    using Use = std::function<void(Texture&)>;
    const auto use = [](const Use& refused) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            Texture none;
            refused(none);
            GLint image = -1;
            glGetIntegeri_v(GL_IMAGE_BINDING_NAME, 0, &image);
            CHECK(image == 0);
            CHECK(glGetError() == GL_NO_ERROR);
        });
    };
    const std::array<uint8_t, 16> bytes = {};
    Vkm::OpenGLTest::requireChildContext();
    CHECK(use([&](Texture& none) {
        const Buffer given("given", 16, bytes.data());
        none.uploadRegion({0, 0, {0, 0}, {1, 1}}, GL_RGBA, GL_UNSIGNED_BYTE, given.span(), 1);
    }) == REFUSED);
    CHECK(use([&](Texture& none) {
        const Buffer given("given", 16, bytes.data());
        none.uploadCompressedRegion({0, 0, {0, 0}, {4, 4}}, given.span());
    }) == REFUSED);
    // The real texture must stay attached. GL would take an attach with no name as a detach.
    CHECK(use([](Texture& none) {
        FrameBuffer framebuffer("framebuffer");
        const Texture held("held", {GL_TEXTURE_2D, GL_RGBA8, 4, 4});
        framebuffer.attach(GL_COLOR_ATTACHMENT0, held);
        framebuffer.attach(GL_COLOR_ATTACHMENT0, none);
        CHECK(attachedType(framebuffer) == GL_TEXTURE);
    }) == REFUSED);
    CHECK(use([](Texture&) {
        FrameBuffer framebuffer("framebuffer");
        const MultisampleTexture held("held", GL_RGBA8, 4, 4, 2);
        framebuffer.attach(GL_COLOR_ATTACHMENT0, held);
        framebuffer.attach(GL_COLOR_ATTACHMENT0, MultisampleTexture());
        CHECK(attachedType(framebuffer) == GL_TEXTURE);
    }) == REFUSED);
    CHECK(use([](Texture& none) {
        FrameBuffer framebuffer("framebuffer");
        const Texture held("held", {GL_TEXTURE_2D_ARRAY, GL_RGBA8, 4, 4, 2, 1});
        framebuffer.attachLayer(GL_COLOR_ATTACHMENT0, held, 0, 1);
        framebuffer.attachLayer(GL_COLOR_ATTACHMENT0, none, 0, 0);
        CHECK(attachedType(framebuffer) == GL_TEXTURE);
    }) == REFUSED);
    CHECK(use([](Texture& none) {
        ReadbackBuffer readback("readback", 16);
        readback.capture(none, 0, 0, GL_RGBA, GL_UNSIGNED_BYTE);
        CHECK(!readback.pending());
    }) == REFUSED);
    CHECK(Vkm::Test::countInLog("level 0 of a texture with 0 levels") == 5);
    CHECK(Vkm::Test::countInLog("given no texture at 0x8ce0") == 1);
}

TEST("a texture made without a context is refused and empty") {
    Vkm::OpenGLTest::requireChildContext();
    const Vkm::Test::Ended ended = Vkm::Test::inChild([] {
        Vkm::OpenGLTest::requireContext();
        Vkm::OpenGLTest::dropContext();
        const Texture texture("texture", {GL_TEXTURE_2D, GL_RGBA8, 4, 4});
        CHECK(texture.id() == 0u);
        CHECK(texture.shape().levels == 0u);
    });
    CHECK(ended == REFUSED);
    CHECK(Vkm::Test::countInLog("a GL object handed no name") == 1);
}

TEST("a view of no texture or of levels that do not exist is refused and empty") {
    enum class Of { Array, None };
    const auto view = [](Of what, uint32_t first, uint32_t count) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            const Texture array("array", {GL_TEXTURE_2D_ARRAY, GL_RGBA8, 2, 2, 2, 2});
            const Texture none;
            const TextureView made = what == Of::Array
                ? TextureView("view", array, GL_RGBA8, first, count)
                : TextureView("none", none, GL_RGBA8, first, count);
            CHECK((made.id() != 0) == (what == Of::Array && count == 1));
            CHECK(glGetError() == GL_NO_ERROR);
        });
    };
    Vkm::OpenGLTest::requireChildContext();
    REQUIRE(view(Of::Array, 1, 1) == Vkm::Test::Ended::Returned);
    CHECK(view(Of::Array, 0, 0) == REFUSED);
    CHECK(view(Of::Array, 0, 3) == REFUSED);
    CHECK(view(Of::Array, 1, 2) == REFUSED);
    CHECK(view(Of::Array, 1, 0xFFFFFFFFu) == REFUSED);
    CHECK(view(Of::None, 0, 1) == REFUSED);
    CHECK(Vkm::Test::countInLog("view 'view' of 0 levels from level 0") == 1);
    CHECK(Vkm::Test::countInLog("view 'view' of 3 levels from level 0") == 1);
    CHECK(Vkm::Test::countInLog("view 'view' of 2 levels from level 1") == 1);
    CHECK(Vkm::Test::countInLog("view 'view' of 4294967295 levels from level 1") == 1);
    CHECK(Vkm::Test::countInLog("view 'none' of no texture") == 1);
}
