// What is refused before it reaches GL. No GL function is loaded, so a call that got through would end its child with a crash.

#include <cstdint>
#include <cstdio>
#include <functional>
#include <limits>
#include <string>

#include "vkm_opengl/buffer/block.h"
#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/buffer/readback_buffer.h"
#include "vkm_opengl/core/context.h"
#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/texture/sampler.h"
#include "vkm_opengl/texture/texture.h"
#include "vkm_opengl/texture/texture_view.h"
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

TEST("a call that its header rules out says why and does not reach OpenGL") {
    struct Row {
        const char*           given;
        const char*           told;
        std::function<void()> call;
    };
    const auto texture = [](const TextureShape& shape, const Sampling& sampling = {}) {
        return [=] { Texture("refused", shape, sampling); };
    };
    const auto sampler = [](const Sampling& sampling) { return [=] { Sampler("refused", sampling); }; };
    const auto with = [](GLenum Sampling::* field, GLenum value) {
        Sampling sampling;
        sampling.*field = value;
        return sampling;
    };
    const TextureShape square = {GL_TEXTURE_2D, GL_RGBA8, 4, 4};
    const TextureShape chain  = {GL_TEXTURE_2D, GL_RGBA8, 4, 4, 1, 3};
    const uint8_t texels[16] = {};
    const uint32_t one = 1;
    const BufferSpan span = {1, 0, sizeof(DrawElementsIndirectCommand)};
    Sampling levelZero;
    levelZero.maxAnisotropy = NAN_DEGREE;

    const Row rows[] = {
        // The chain of a 4x4 texture has three levels, and that of a 4x4x8 3D texture has four.
        {"2D, a level too many", "4 levels of texture 'refused', whose chain holds 1 to 3", texture({GL_TEXTURE_2D, GL_RGBA8, 4, 4, 1, 4})},
        {"2D, no level", "0 levels of texture 'refused', whose chain holds 1 to 3", texture({GL_TEXTURE_2D, GL_RGBA8, 4, 4, 1, 0})},
        {"array, a level too many", "4 levels of texture 'refused', whose chain holds 1 to 3", texture({GL_TEXTURE_2D_ARRAY, GL_RGBA8, 4, 4, 2, 4})},
        {"cube, a level too many", "4 levels of texture 'refused', whose chain holds 1 to 3", texture({GL_TEXTURE_CUBE_MAP, GL_RGBA8, 4, 4, 1, 4})},
        {"cube array, a level too many", "4 levels of texture 'refused', whose chain holds 1 to 3", texture({GL_TEXTURE_CUBE_MAP_ARRAY, GL_RGBA8, 4, 4, 1, 4})},
        {"3D, a level too many", "5 levels of texture 'refused', whose chain holds 1 to 4", texture({GL_TEXTURE_3D, GL_RGBA8, 4, 4, 8, 5})},
        {"2D, no width", "a 0x4x1 texture 'refused' has no texel to store", texture({GL_TEXTURE_2D, GL_RGBA8, 0, 4})},
        {"2D, no height", "a 4x0x1 texture 'refused' has no texel to store", texture({GL_TEXTURE_2D, GL_RGBA8, 4, 0})},
        {"array, no layer", "a 4x4x0 texture 'refused' has no texel to store", texture({GL_TEXTURE_2D_ARRAY, GL_RGBA8, 4, 4, 0})},
        {"3D, no depth", "a 4x4x0 texture 'refused' has no texel to store", texture({GL_TEXTURE_3D, GL_RGBA8, 4, 4, 0})},
        {"cube array, no cube", "a 4x4x0 texture 'refused' has no texel to store", texture({GL_TEXTURE_CUBE_MAP_ARRAY, GL_RGBA8, 4, 4, 0})},
        {"multisampled kind", "texture 'refused' of kind 0x9100, which no Texture is", texture({GL_TEXTURE_2D_MULTISAMPLE, GL_RGBA8, 4, 4})},
        {"cube, unequal sides", "a cube 'refused' of 4x2 faces", texture({GL_TEXTURE_CUBE_MAP, GL_RGBA8, 4, 2})},
        {"cube array, unequal sides", "a cube 'refused' of 4x2 faces", texture({GL_TEXTURE_CUBE_MAP_ARRAY, GL_RGBA8, 4, 2})},
        {"2D, with depth", "a 2D texture or a cube 'refused' 2 deep", texture({GL_TEXTURE_2D, GL_RGBA8, 4, 4, 2})},
        {"cube, with depth", "a 2D texture or a cube 'refused' 2 deep", texture({GL_TEXTURE_CUBE_MAP, GL_RGBA8, 4, 4, 2})},

        {"wrapT", "one Sampling names not", texture(square, with(&Sampling::wrapT, GL_NONE))},
        {"wrapR", "one Sampling names not", texture(square, with(&Sampling::wrapR, GL_NONE))},
        {"compare before the first", "one Sampling names not", texture(square, with(&Sampling::compare, GL_NEVER - 1))},
        {"compare after the last", "one Sampling names not", texture(square, with(&Sampling::compare, GL_ALWAYS + 1))},
        {"magFilter of a sampler", "one Sampling names not", sampler(with(&Sampling::magFilter, GL_LINEAR_MIPMAP_LINEAR))},
        {"anisotropy of a texture", "not a finite degree", texture(chain, trilinear(NAN_DEGREE))},
        {"anisotropy of a sampler", "not a finite degree", sampler(trilinear(NAN_DEGREE))},
        {"anisotropy with no mip filter", "not a finite degree", sampler(levelZero)},

        {"Buffer", "buffer 'refused' made of no bytes", [] { Buffer("refused", 0); }},
        {"ReadbackBuffer", "buffer 'refused' made of no bytes", [] { ReadbackBuffer("refused", 0); }},
        {"Buffer::clear", "clear on a buffer holding no name", [] { Buffer().clear(GL_R8UI, GL_RED_INTEGER, GL_UNSIGNED_BYTE, nullptr); }},
        {"Block::sendPrefix", "5 bytes read of a 4 byte block", [] { Block<uint32_t>("refused").sendPrefix(1, 5); }},

        {"VertexArray::setDivisor", "setDivisor on a vertex array holding no name", [] { VertexArray().setDivisor(0, 1); }},
        {"VertexArray::setAttribute", "setAttribute on a vertex array holding no name", [] { VertexArray().setAttribute(0, 0, 4, GL_FLOAT, 0); }},
        {"VertexArray::setVertexBuffer", "setVertexBuffer on a vertex array holding no name", [&] { VertexArray().setVertexBuffer(0, span, 16); }},
        {"VertexArray::setIndexBuffer", "setIndexBuffer on a vertex array holding no name", [] { VertexArray().setIndexBuffer(Buffer()); }},
        {"VertexArray::drawArrays", "drawArrays on a vertex array holding no name", [] { VertexArray().drawArrays(GL_POINTS, 0, 1); }},
        {"VertexArray::drawElementsBaseVertex", "drawElementsBaseVertex on a vertex array holding no name", [] { VertexArray().drawElementsBaseVertex(GL_POINTS, 1, 0, 0); }},
        {"VertexArray::drawArraysInstanced", "drawArraysInstanced on a vertex array holding no name", [] { VertexArray().drawArraysInstanced(GL_POINTS, 0, 1, 1); }},
        {"VertexArray::multiDrawArrays", "multiDrawArrays on a vertex array holding no name", [&] { VertexArray().multiDrawArrays(GL_POINTS, &one, &one, 1); }},
        {"VertexArray::multiDrawElementsIndirect", "multiDrawElementsIndirect on a vertex array holding no name", [&] { VertexArray().multiDrawElementsIndirect(GL_POINTS, span); }},

        {"Texture::upload", "level 0 of a texture with 0 levels", [&] { Texture().upload(0, GL_RGBA, GL_UNSIGNED_BYTE, texels); }},
        {"Texture::uploadRegion", "level 0 of a texture with 0 levels", [&] { Texture().uploadRegion({0, 0, {0, 0}, {1, 1}}, GL_RGBA, GL_UNSIGNED_BYTE, span, 1); }},
        {"Texture::uploadCompressed", "level 0 of a texture with 0 levels", [&] { Texture().uploadCompressed(0, texels, 16); }},
        {"Texture::uploadCompressedRegion", "level 0 of a texture with 0 levels", [&] { Texture().uploadCompressedRegion({0, 0, {0, 0}, {4, 4}}, span); }},
        {"Texture::clear", "level 0 of a texture with 0 levels", [] { Texture().clear(0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr); }},
        {"Texture::bindImage", "level 0 of a texture with 0 levels", [] { Texture().bindImage(0, GL_READ_ONLY); }},
        {"Texture::copyFrom", "level 0 copied between textures with 0 and 0 levels", [] { Texture().copyFrom(Texture(), 0, 0, 0, 0); }},
        {"Texture::generateMipmaps", "generateMipmaps on a texture holding no name", [] { Texture().generateMipmaps(); }},
        {"Texture::setSwizzle", "setSwizzle on a texture holding no name", [] { Texture().setSwizzle({GL_RED, GL_RED, GL_RED, GL_ONE}); }},
        {"TextureView", "view 'refused' of no texture", [] { TextureView("refused", Texture(), GL_RGBA8, 0, 1); }},
    };
    for (const Row& row : rows) {
        std::printf("  %s\n", row.given);
        const int before = Vkm::Test::countInLog(row.told);
        CHECK(Vkm::Test::inChild(row.call) == REFUSED);
        CHECK(Vkm::Test::countInLog(row.told) == before + 1);
    }
}
