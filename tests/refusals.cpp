// What is refused before it reaches GL. No GL function is loaded, so a call that got through would end its child with a crash.

#include <cstdint>
#include <functional>
#include <limits>
#include <string>

#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/buffer/readback_buffer.h"
#include "vkm_opengl/core/context.h"
#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/texture/sampler.h"
#include "vkm_opengl/texture/texture.h"
#include "vkm_opengl/vertex/vertex_array.h"

#include "refused.h"
#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

using namespace Vkm::OpenGL;
using Vkm::OpenGLTest::REFUSED;

namespace {

constexpr GLenum MULTISAMPLE_COVERAGE_MODES_NV   = 0x8E12;  ///< Of NV_framebuffer_multisample_coverage, two values for each mode. The 4.5 loader does not name it.
constexpr GLenum SUPPORTED_MULTISAMPLE_MODES_AMD = 0x91B7;  ///< Of AMD_framebuffer_multisample_advanced, three values for each mode. The 4.5 loader does not name it.

int g_asked = 0;  ///< How many times asking() was called.

// Stands in for the driver's glGetIntegerv.
void GLAD_API_PTR asking(GLenum, GLint*) {
    ++g_asked;
}

constexpr float NAN_DEGREE = std::numeric_limits<float>::quiet_NaN();

Sampling trilinear(float anisotropy) {
    Sampling sampling;
    sampling.minFilter     = GL_LINEAR_MIPMAP_LINEAR;
    sampling.maxAnisotropy = anisotropy;
    return sampling;
}

} // namespace

TEST("integer() refuses a name that it does not take and does not ask the driver") {
    // Lists of formats and of multisample modes, the viewport, a limit that integer() does not take, and a name that GL does not have.
    const GLenum refused[] = {
        GL_COMPRESSED_TEXTURE_FORMATS,
        GL_PROGRAM_BINARY_FORMATS,
        GL_SHADER_BINARY_FORMATS,
        SUPPORTED_MULTISAMPLE_MODES_AMD,
        MULTISAMPLE_COVERAGE_MODES_NV,
        GL_VIEWPORT,
        GL_MAX_3D_TEXTURE_SIZE,
        0xFFFF,
    };
    for (const GLenum name : refused) {
        const Vkm::Test::Ended ended = Vkm::Test::inChild([name] {
            glad_glGetIntegerv = asking;
            CHECK(integer(name) == 0);
            CHECK(g_asked == 0);
        });
        CHECK(ended == REFUSED);
    }
    const std::string said = ") asks for a name it does not take";
    const char* asked[]    = {"0x86a3", "0x87ff", "0x8df8", "0x91b7", "0x8e12", "0xba2", "0x8073", "0xffff"};
    for (const char* name : asked) {
        CHECK(Vkm::Test::countInLog("integer(" + std::string(name) + said) == 1);
    }
}

TEST("a setter of the drawing state refuses a value that its header rules out") {
    CHECK(Vkm::Test::inChild([] { setCullFace(GL_NONE); }) == REFUSED);
    CHECK(Vkm::Test::inChild([] { setFrontFace(GL_NONE); }) == REFUSED);
    CHECK(Vkm::Test::inChild([] { setPolygonMode(GL_TRIANGLES); }) == REFUSED);
    CHECK(Vkm::Test::inChild([] { setPolygonMode(GL_NONE); }) == REFUSED);
    CHECK(Vkm::Test::inChild([] { setClipControl(GL_NONE, GL_ZERO_TO_ONE); }) == REFUSED);
    CHECK(Vkm::Test::inChild([] { setClipControl(GL_UPPER_LEFT, GL_NONE); }) == REFUSED);
    CHECK(Vkm::Test::inChild([] { setDefaultState(GL_LESS, GL_TRIANGLES); }) == REFUSED);
    CHECK(Vkm::Test::countInLog("faces 0x0 culled") == 1);
    CHECK(Vkm::Test::countInLog("a front face wound 0x0") == 1);
    CHECK(Vkm::Test::countInLog("polygons rasterized as 0x4") == 1);
    CHECK(Vkm::Test::countInLog("polygons rasterized as 0x0") == 1);
    CHECK(Vkm::Test::countInLog("clip space's origin") == 2);
    CHECK(Vkm::Test::countInLog("a default state culling 0x4") == 1);
}

TEST("a texture, a buffer or a sampler made from values that its header rules out is refused") {
    const auto made = [](const std::function<GLuint()>& make) {
        return Vkm::Test::inChild([=] { CHECK(make() == 0u); });
    };
    const auto texture = [](GLenum target, uint32_t width, uint32_t height, uint32_t depth, uint32_t levels) {
        return [=] { return Texture("refused", {target, GL_RGBA8, width, height, depth, levels}).id(); };
    };

    // The chain of a 4x4 texture has three levels, and that of a 4x4x8 3D texture has four.
    CHECK(made(texture(GL_TEXTURE_2D, 4, 4, 1, 4)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_2D, 4, 4, 1, 0)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_2D_ARRAY, 4, 4, 2, 4)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_CUBE_MAP, 4, 4, 1, 4)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_CUBE_MAP_ARRAY, 4, 4, 1, 4)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_3D, 4, 4, 8, 5)) == REFUSED);

    // Each has no texel to store.
    CHECK(made(texture(GL_TEXTURE_2D, 0, 4, 1, 1)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_2D, 4, 0, 1, 1)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_2D_ARRAY, 4, 4, 0, 1)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_3D, 4, 4, 0, 1)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_CUBE_MAP_ARRAY, 4, 4, 0, 1)) == REFUSED);
    CHECK(made([] { return Buffer("refused", 0).id(); }) == REFUSED);
    CHECK(made([] { return static_cast<GLuint>(ReadbackBuffer("refused", 0).size()); }) == REFUSED);

    // A multisampled kind, a cube with unequal sides, and a 2D texture or a cube with depth.
    CHECK(made(texture(GL_TEXTURE_2D_MULTISAMPLE, 4, 4, 1, 1)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_CUBE_MAP, 4, 2, 1, 1)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_CUBE_MAP_ARRAY, 4, 2, 1, 1)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_2D, 4, 4, 2, 1)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_CUBE_MAP, 4, 4, 2, 1)) == REFUSED);

    // Sampling does not list these values.
    const auto sampled = [](const std::function<void(Sampling&)>& set) {
        return [=] {
            Sampling sampling;
            set(sampling);
            return Texture("refused", {GL_TEXTURE_2D, GL_RGBA8, 4, 4}, sampling).id();
        };
    };
    CHECK(made(sampled([](Sampling& sampling) { sampling.wrapT = GL_NONE; })) == REFUSED);
    CHECK(made(sampled([](Sampling& sampling) { sampling.wrapR = GL_NONE; })) == REFUSED);
    CHECK(made(sampled([](Sampling& sampling) { sampling.compare = GL_NEVER - 1; })) == REFUSED);
    CHECK(made(sampled([](Sampling& sampling) { sampling.compare = GL_ALWAYS + 1; })) == REFUSED);
    CHECK(made([] {
        Sampling sampling;
        sampling.magFilter = GL_LINEAR_MIPMAP_LINEAR;
        return Sampler("refused", sampling).id();
    }) == REFUSED);

    // Not finite, for a filter that reads the mip chain and for one that reads level 0 alone.
    CHECK(made([] {
        return Texture("refused", {GL_TEXTURE_2D, GL_RGBA8, 4, 4, 1, 3}, trilinear(NAN_DEGREE)).id();
    }) == REFUSED);
    CHECK(made([] { return Sampler("refused", trilinear(NAN_DEGREE)).id(); }) == REFUSED);
    CHECK(made([] {
        Sampling levelZero;
        levelZero.maxAnisotropy = NAN_DEGREE;
        return Sampler("refused", levelZero).id();
    }) == REFUSED);

    CHECK(Vkm::Test::countInLog("whose chain holds") == 6);
    CHECK(Vkm::Test::countInLog("has no texel to store") == 5);
    CHECK(Vkm::Test::countInLog("made of no bytes") == 2);
    CHECK(Vkm::Test::countInLog("which no Texture is") == 1);
    CHECK(Vkm::Test::countInLog("faces") == 2);
    CHECK(Vkm::Test::countInLog("2 deep") == 2);
    CHECK(Vkm::Test::countInLog("one Sampling names not") == 5);
    CHECK(Vkm::Test::countInLog("not a finite degree") == 3);
}

TEST("an empty vertex array refuses to be set or drawn") {
    const auto use = [](const std::function<void(VertexArray&)>& refused) {
        return Vkm::Test::inChild([=] {
            VertexArray none;
            refused(none);
        });
    };
    CHECK(use([](VertexArray& none) { none.setDivisor(0, 1); }) == REFUSED);
    CHECK(use([](VertexArray& none) { none.setAttribute(0, 0, 4, GL_FLOAT, 0); }) == REFUSED);
    CHECK(use([](VertexArray& none) { none.drawArrays(GL_POINTS, 0, 1); }) == REFUSED);
    CHECK(use([](VertexArray& none) { none.drawElementsBaseVertex(GL_POINTS, 1, 0, 0); }) == REFUSED);
    CHECK(use([](VertexArray& none) { none.drawArraysInstanced(GL_POINTS, 0, 1, 1); }) == REFUSED);
    CHECK(use([](VertexArray& none) {
        const uint32_t firsts[1] = {0};
        const uint32_t counts[1] = {1};
        none.multiDrawArrays(GL_POINTS, firsts, counts, 1);
    }) == REFUSED);
    const char* calls[] = {
        "setDivisor",
        "setAttribute",
        "drawArrays",
        "drawElementsBaseVertex",
        "drawArraysInstanced",
        "multiDrawArrays",
    };
    for (const char* call : calls) {
        CHECK(Vkm::Test::countInLog(std::string(call) + " on a vertex array holding no name") == 1);
    }
}

TEST("an empty texture refuses to be filled, copied, configured or bound as an image") {
    const auto use = [](const std::function<void(Texture&)>& refused) {
        return Vkm::Test::inChild([=] {
            Texture none;
            refused(none);
        });
    };
    const uint8_t bytes[16] = {};
    CHECK(use([&](Texture& none) { none.upload(0, GL_RGBA, GL_UNSIGNED_BYTE, bytes); }) == REFUSED);
    CHECK(use([&](Texture& none) { none.uploadCompressed(0, bytes, 16); }) == REFUSED);
    CHECK(use([](Texture& none) { none.clear(0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr); }) == REFUSED);
    CHECK(use([](Texture& none) { none.copyFrom(Texture(), 0, 0, 0, 0); }) == REFUSED);
    CHECK(use([](Texture& none) { none.generateMipmaps(); }) == REFUSED);
    CHECK(use([](Texture& none) { none.setSwizzle({GL_RED, GL_RED, GL_RED, GL_ONE}); }) == REFUSED);
    CHECK(use([](Texture& none) { none.bindImage(0, GL_READ_ONLY); }) == REFUSED);
    CHECK(Vkm::Test::countInLog("level 0 of a texture with 0 levels") == 4);
    CHECK(Vkm::Test::countInLog("level 0 copied between textures with 0 and 0 levels") == 1);
    CHECK(Vkm::Test::countInLog("generateMipmaps on a texture holding no name") == 1);
    CHECK(Vkm::Test::countInLog("setSwizzle on a texture holding no name") == 1);
}
