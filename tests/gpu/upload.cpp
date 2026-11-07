// What an upload, a copy or a clear leaves in a buffer, a block or a texture, level by level and layer by layer, and what one, a view, an image bind or an attachment past the end, over itself or of none does, with the asserts on and off.

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

#include "vkm_opengl/buffer/block.h"
#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/buffer/readback_buffer.h"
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

std::vector<uint8_t> texelsOf(const Texture& texture, uint32_t level) {
    std::vector<uint8_t> texels(
        size_t{4} * texture.width(level) * texture.height(level) * texture.layers(level)
    );
    const auto room = static_cast<GLsizei>(texels.size());
    glGetTextureImage(
        texture.id(),
        static_cast<GLint>(level),
        GL_RGBA,
        GL_UNSIGNED_BYTE,
        room,
        texels.data()
    );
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

} // namespace

TEST("a block makes its buffer from the first value sent, sends a change, and does not send again what it holds") {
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

    // Behind the block's back, as nothing else may: what it holds is not sent again.
    glNamedBufferSubData(block.buffer().id(), 0, sizeof(first), &first);
    block.send(second);
    CHECK(held(block).count == 1u);
}

TEST("a prefix send's copy is what the GPU holds from its first send, past the prefix too") {
    Vkm::OpenGLTest::requireContext();
    Block<Counted> block("counted");

    // The first send makes the buffer from the whole block, though it counts one item.
    const Counted first = {1, {7, 8, 9, 10}};
    block.sendPrefix(first, sizeof(uint32_t) * 2);

    // A longer prefix equal to what the copy would hold had it copied the prefix alone.
    const Counted longer = {1, {7, 0, 0, 0}};
    block.sendPrefix(longer, sizeof(Counted));
    const Counted gpu = held(block);
    CHECK(gpu.count == 1u);
    CHECK(gpu.items[1] == 0u);
    CHECK(gpu.items[3] == 0u);
}

TEST("a prefix send compares the prefix alone, so a change past it sends nothing") {
    Vkm::OpenGLTest::requireContext();
    Block<Counted> block("counted");
    const Counted first = {1, {7, 8, 9, 10}};
    block.sendPrefix(first, sizeof(uint32_t) * 2);

    // Behind the block's back, as nothing else may: what is sent next is seen only if it is sent.
    const Counted behind = {5, {5, 5, 5, 5}};
    glNamedBufferSubData(block.buffer().id(), 0, sizeof(behind), &behind);
    const Counted pastPrefix = {1, {7, 0, 0, 0}};
    block.sendPrefix(pastPrefix, sizeof(uint32_t) * 2);
    CHECK(held(block).count == 5u);
}

TEST("a block binds its buffer once sent, and nothing before") {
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

TEST("a texture's rows are read tightly packed, whatever their width, with no setup past load()") {
    Vkm::OpenGLTest::requireContext();
    // Rows of three one-byte texels: at GL's own alignment of four, each would be read a byte longer.
    const std::array<uint8_t, 9> pixels = {1, 2, 3, 4, 5, 6, 7, 8, 9};
    Texture texture("odd rows", {GL_TEXTURE_2D, GL_R8, 3, 3});
    texture.upload(0, GL_RED, GL_UNSIGNED_BYTE, pixels.data());

    std::array<uint8_t, 9> read = {};
    glGetTextureImage(texture.id(), 0, GL_RED, GL_UNSIGNED_BYTE, sizeof(read), read.data());
    CHECK(read == pixels);
}

TEST("an upload fills one level of any kind of texture, every layer, face or slice of it") {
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

TEST("a level made from level 0 holds what level 0 averages to") {
    Vkm::OpenGLTest::requireContext();
    Texture texture("chain", {GL_TEXTURE_2D, GL_RGBA8, 2, 2, 1, 2});
    const std::array<uint8_t, 16> pixels = {0, 0, 0, 0, 200, 200, 200, 200, 0, 0, 0, 0, 200, 200, 200, 200};
    texture.upload(0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    texture.generateMipmaps();
    const std::vector<uint8_t> top = texelsOf(texture, 1);
    // GL stores either of the format's two steps nearest what it computes, the nearer preferred: 100, or one either side.
    CHECK(top[0] >= 99);
    CHECK(top[0] <= 101);
}

TEST("a compressed upload fills a level with its blocks") {
    Vkm::OpenGLTest::requireContext();
    // One RGTC1 block: red 255 at endpoint 0 and every index 0.
    const std::array<uint8_t, 8> block = {255, 0, 0, 0, 0, 0, 0, 0};
    Texture texture("blocks", {GL_TEXTURE_2D, GL_COMPRESSED_RED_RGTC1, 4, 4});
    texture.uploadCompressed(0, block.data(), sizeof(block));
    std::array<uint8_t, 16> red = {};
    glGetTextureImage(texture.id(), 0, GL_RED, GL_UNSIGNED_BYTE, sizeof(red), red.data());
    CHECK(red[0] == 255);
    CHECK(red[15] == 255);
}

TEST("a copy writes the layers asked for from another texture, and leaves the rest") {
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

TEST("a buffer's copy writes the bytes asked for from another's offset at its own, and a clear fills it whole") {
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

TEST("a block's prefix past its struct stops the program where the consumer's asserts run, and where they do not, it is logged and nothing is sent, so the same struct sent whole next arrives") {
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

TEST("a buffer's write, read, span or copy past its end, a copy over the range it reads, a write or read through null, or a clear of no buffer, stops the program with the library's asserts on, saying why, and with them off each is logged and does nothing, a span so asked for empty") {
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
    // So far that adding the bytes wraps to a sum that fits.
    CHECK(use(Use::Write, 0, 0xFFFFFFFEu) == REFUSED);
    CHECK(use(Use::Read, 0, 0xFFFFFFFEu) == REFUSED);
    CHECK(use(Use::Span, 0, 0xFFFFFFFEu) == REFUSED);
    CHECK(use(Use::Copy, 0, 0xFFFFFFFEu) == REFUSED);
    // Past the end too, so one through null that went on would be refused there, and logged twice.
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

TEST("a buffer's write, read or copy of no bytes, from or into null, or a range bound of none, does nothing: nothing logged, no GL error, the buffer holding what it held and the range bound before still bound") {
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

TEST("an upload given no pixels or past the levels stops the program with the library's asserts on, saying why, and with them off each is logged and uploads nothing") {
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
    // Past the levels too, so one through null that went on would be refused there, and logged twice.
    CHECK(upload(2, false, false) == REFUSED);
    CHECK(upload(2, false, true) == REFUSED);
    CHECK(upload(2, true, false) == REFUSED);
    CHECK(upload(2, true, true) == REFUSED);
    CHECK(Vkm::Test::countInLog("given no pixels to upload") == 2);
    CHECK(Vkm::Test::countInLog("level 2 of a texture with 2 levels") == 2);
}

TEST("a clear, a copy, an image or an attachment past the levels or layers stops the program with the library's asserts on, and with them off each is logged and does nothing") {
    enum class Use { Clear, Copy, Image, Attach, AttachLayer };
    const auto use = [](Use what, uint32_t level, uint32_t layer) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            Texture array("array", {GL_TEXTURE_2D_ARRAY, GL_RGBA8, 2, 2, 2, 2});
            const uint32_t zero = 0;
            FrameBuffer  target("target");
            const GLenum point = GL_COLOR_ATTACHMENT0;
            {
                // Attached first, and let go of as it is deleted, unless an attach refused took its place in what the library remembers.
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

TEST("a copy from a texture of another kind, format or size, from levels or into layers it has not, or over the layers it reads, or an image bound for an access but a read, a write or both, stops the program with the library's asserts on, and with them off it is logged and does nothing") {
    using Use = std::function<void(Texture&)>;
    const auto use = [](const Use& refused) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            // Three layers, the first white: a copy over itself that went on would write it over the next.
            Texture array("array", {GL_TEXTURE_2D_ARRAY, GL_RGBA8, 2, 2, 3, 2});
            std::array<uint8_t, 16> white = {};
            white.fill(255);
            array.clear(0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glTextureSubImage3D(array.id(), 0, 0, 0, 0, 2, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, white.data());
            refused(array);
            GLint image = -1;
            glGetIntegeri_v(GL_IMAGE_BINDING_NAME, 0, &image);
            CHECK(image == 0);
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
    CHECK(use([](Texture& array) { array.bindImage(0, GL_TEXTURE_2D); }) == REFUSED);
    const std::string into = ", to a 0x8c1a one of 0x8058, 2x2";
    CHECK(Vkm::Test::countInLog("a copy from a 0x8c1a texture of 0x881a, 2x2" + into) == 1);
    CHECK(Vkm::Test::countInLog("a copy from a 0x806f texture of 0x8058, 2x2" + into) == 1);
    CHECK(Vkm::Test::countInLog("a copy from a 0x8c1a texture of 0x8058, 2x4" + into) == 1);
    CHECK(Vkm::Test::countInLog("level 1 copied between textures with 1 and 2 levels") == 1);
    CHECK(Vkm::Test::countInLog("3 layers copied from layer 0 of 4 to layer 1 of 3") == 1);
    CHECK(Vkm::Test::countInLog("2 layers of texture") == 1);
    CHECK(Vkm::Test::countInLog("copied over themselves, from layer 0 to layer 1") == 1);
    CHECK(Vkm::Test::countInLog("an image bound for access 0xde1") == 1);
}

TEST("an image bound for a read, a write or both binds the level asked for") {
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

TEST("no texture filled, copied into, mipmapped, swizzled, bound as an image, attached, attached as a layer or captured stops the program with the library's asserts on, and with them off each is logged and does nothing") {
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
    CHECK(use([&](Texture& none) { none.upload(0, GL_RGBA, GL_UNSIGNED_BYTE, bytes.data()); }) == REFUSED);
    CHECK(use([&](Texture& none) { none.uploadCompressed(0, bytes.data(), 16); }) == REFUSED);
    CHECK(use([](Texture& none) { none.clear(0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr); }) == REFUSED);
    CHECK(use([](Texture& none) { none.copyFrom(Texture(), 0, 0, 0, 0); }) == REFUSED);
    CHECK(use([](Texture& none) { none.generateMipmaps(); }) == REFUSED);
    CHECK(use([](Texture& none) { none.setSwizzle({GL_RED, GL_RED, GL_RED, GL_ONE}); }) == REFUSED);
    CHECK(use([](Texture& none) { none.bindImage(0, GL_READ_ONLY); }) == REFUSED);
    // Each attached over a made one, which it leaves attached: GL would take no name as a detach.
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
    CHECK(Vkm::Test::countInLog("level 0 of a texture with 0 levels") == 7);
    CHECK(Vkm::Test::countInLog("level 0 copied between textures with 0 and 0 levels") == 1);
    CHECK(Vkm::Test::countInLog("generateMipmaps on a texture holding no name") == 1);
    CHECK(Vkm::Test::countInLog("setSwizzle on a texture holding no name") == 1);
    CHECK(Vkm::Test::countInLog("given no texture at 0x8ce0") == 1);
}

TEST("a texture made with no context current stops the program with the library's asserts on, and with them off it is logged and holds no name and no level") {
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

TEST("a view of no texture, of no levels or of levels past the texture's, or a copy so far that adding its count wraps, stops the program with the library's asserts on, and with them off each is logged and does nothing, a view so made holding no name") {
    enum class Use { View, Copy, ViewOfNone };
    const auto use = [](Use what, uint32_t first, uint32_t count) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            Texture array("array", {GL_TEXTURE_2D_ARRAY, GL_RGBA8, 2, 2, 2, 2});
            GLuint made = 0;
            if (what == Use::Copy)       array.copyFrom(array, 0, first, 0, count);
            if (what == Use::ViewOfNone) made = TextureView("none", Texture(), GL_RGBA8, first, count).id();
            if (what == Use::View)       made = TextureView("view", array, GL_RGBA8, first, count).id();
            CHECK((made != 0) == (what == Use::View && count == 1));
            CHECK(glGetError() == GL_NO_ERROR);
        });
    };
    Vkm::OpenGLTest::requireChildContext();
    REQUIRE(use(Use::View, 1, 1) == Vkm::Test::Ended::Returned);
    REQUIRE(use(Use::Copy, 1, 1) == Vkm::Test::Ended::Returned);
    CHECK(use(Use::View, 0, 0) == REFUSED);
    CHECK(use(Use::View, 0, 3) == REFUSED);
    CHECK(use(Use::View, 1, 2) == REFUSED);
    CHECK(use(Use::View, 1, 0xFFFFFFFFu) == REFUSED);
    CHECK(use(Use::Copy, 0xFFFFFFFFu, 2) == REFUSED);
    CHECK(use(Use::ViewOfNone, 0, 1) == REFUSED);
    CHECK(Vkm::Test::countInLog("view 'view' of 0 levels from level 0") == 1);
    CHECK(Vkm::Test::countInLog("view 'view' of 3 levels from level 0") == 1);
    CHECK(Vkm::Test::countInLog("view 'view' of 2 levels from level 1") == 1);
    CHECK(Vkm::Test::countInLog("view 'view' of 4294967295 levels from level 1") == 1);
    CHECK(Vkm::Test::countInLog("2 layers copied from layer 4294967295 of 2") == 1);
    CHECK(Vkm::Test::countInLog("view 'none' of no texture") == 1);
}
