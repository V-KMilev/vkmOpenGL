// Objects on a real context: the error check, moves, labels, debug output, how textures, views and samplers are made and sample, and what one refused is made as.

#include <EGL/egl.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <utility>

#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/buffer/readback_buffer.h"
#include "vkm_opengl/core/debug.h"
#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/load.h"
#include "vkm_opengl/core/object.h"
#include "vkm_opengl/detail/error_handle.h"
#include "vkm_opengl/shader/compute_shader.h"
#include "vkm_opengl/target/frame_buffer.h"
#include "vkm_opengl/texture/multisample_texture.h"
#include "vkm_opengl/texture/sampler.h"
#include "vkm_opengl/texture/texture.h"
#include "vkm_opengl/texture/texture_view.h"
#include "vkm_opengl/vertex/vertex_array.h"

#include "gpu/context.h"
#include "refused.h"
#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

using namespace Vkm::OpenGL;
using Vkm::OpenGLTest::REFUSED;

namespace {

// A buffer handed the names a test gives it: a made one, then none, as one whose making failed is.
class Handed : public Object {
    public:
        Handed() : Object(Kind::Buffer) {}
        ~Handed() override = default;

        Handed(const Handed& other) = delete;
        Handed& operator=(const Handed& other) = delete;

        Handed(Handed && other) = delete;
        Handed& operator=(Handed && other) = delete;

        bool hand(GLuint name) { return adopt(name, "handed"); }
};

std::string labelOf(GLenum identifier, GLuint name) {
    // Room for the longest label the driver keeps, its NUL counted.
    GLint longest = 0;
    glGetIntegerv(GL_MAX_LABEL_LENGTH, &longest);
    std::string label(static_cast<size_t>(longest), '\0');
    GLsizei length = 0;
    glGetObjectLabel(identifier, name, static_cast<GLsizei>(label.size()), &length, label.data());
    label.resize(static_cast<size_t>(length));
    return label;
}

GLfloat sampledAnisotropy(GLuint name) {
    GLfloat degree = 0.0f;
    glGetTextureParameterfv(name, GL_TEXTURE_MAX_ANISOTROPY, &degree);
    return degree;
}

GLint parameterOf(GLuint name, GLenum parameter) {
    GLint value = 0;
    glGetTextureParameteriv(name, parameter, &value);
    return value;
}

GLint levelParameterOf(GLuint name, GLint level, GLenum parameter) {
    GLint value = 0;
    glGetTextureLevelParameteriv(name, level, parameter, &value);
    return value;
}

constexpr float NAN_DEGREE      = std::numeric_limits<float>::quiet_NaN();  ///< A degree of anisotropy computed as 0 / 0.
constexpr float INFINITE_DEGREE = std::numeric_limits<float>::infinity();   ///< One computed as 1 / 0.

Sampling trilinear(float anisotropy) {
    Sampling sampling;
    sampling.minFilter     = GL_LINEAR_MIPMAP_LINEAR;
    sampling.maxAnisotropy = anisotropy;
    return sampling;
}

} // namespace

TEST("VKM_OPENGL_CHECK runs its call exactly once, and not at all under a branch not taken") {
    // With the checks on, it reads GL's queue after the call, which needs a context.
    Vkm::OpenGLTest::requireContext();
    int calls = 0;
    VKM_OPENGL_CHECK(++calls);
    CHECK(calls == 1);
    if (calls == 0) VKM_OPENGL_CHECK(++calls);
    CHECK(calls == 1);
}

TEST("a check that finds an error in GL's queue stops the program, on a fatal line naming it") {
    const auto checkIn = [](bool erring) {
        return Vkm::Test::inChild([erring] {
            Vkm::OpenGLTest::requireContext();
            if (erring) glEnable(GL_NONE);
            checkGLError("caller.cpp", 7, "draw");
        });
    };
    Vkm::OpenGLTest::requireChildContext();
    REQUIRE(checkIn(false) == Vkm::Test::Ended::Returned);
    CHECK(checkIn(true) == Vkm::Test::Ended::Stopped);
    const std::string said = "[FATAL] VKM_OPENGL_CHECK failed at caller.cpp:7 in draw: GL error 0x500";
    CHECK(Vkm::Test::logText().find(said) != std::string::npos);
}

TEST("an object moved from holds no name, and deletes nothing as it goes") {
    Vkm::OpenGLTest::requireContext();
    std::optional<Buffer> from(std::in_place, "from", 16u);
    const uint32_t name = from->id();
    Buffer to(std::move(*from));
    CHECK(from->id() == 0u);
    CHECK(from->size() == 0u);
    CHECK(to.id() == name);
    CHECK(to.size() == 16u);
    from.reset();
    CHECK(glIsBuffer(name) == GL_TRUE);

    // Assigned to, an object deletes the name it held and keeps the one moved in.
    Buffer assigned("assigned", 16);
    const uint32_t replaced = assigned.id();
    assigned = std::move(to);
    CHECK(to.id() == 0u);
    CHECK(assigned.id() == name);
    CHECK(glIsBuffer(replaced) == GL_FALSE);
    CHECK(glIsBuffer(name) == GL_TRUE);
}

TEST("an object made by default holds no name, a texture so made reports no size, a sampler so made binds none, and a sampling set on a texture so made reaches no GL call") {
    Vkm::OpenGLTest::requireContext();
    const Texture texture;
    const MultisampleTexture multisampled;
    const Buffer buffer;
    const VertexArray array;
    const ReadbackBuffer readback;
    CHECK(texture.id() == 0u);
    CHECK(texture.width() == 0u);
    CHECK(texture.layers() == 0u);
    CHECK(multisampled.id() == 0u);
    CHECK(multisampled.width() == 0u);
    CHECK(buffer.id() == 0u);
    CHECK(!buffer.span());
    CHECK(array.id() == 0u);
    CHECK(readback.size() == 0u);
    CHECK(readback.data() == nullptr);

    // A sampler made by default unbinds the one a unit held, so the texture there reads as it says.
    const Sampler sampler("sampler", Sampling{});
    const Sampler none;
    sampler.bindSlot(4);
    none.bindSlot(4);
    GLint bound = -1;
    glGetIntegeri_v(GL_SAMPLER_BINDING, 4, &bound);
    CHECK(bound == 0);

    // A sampling set on none is kept, and reaches no GL call, which on no name would be an error.
    Texture configured;
    configured.setSampling(trilinear(2.0f));
    CHECK(configured.sampling() == trilinear(2.0f));
    CHECK(glGetError() == GL_NO_ERROR);
}

TEST("every kind of object carries the name it is made with as its label") {
    Vkm::OpenGLTest::requireContext();
    const auto folder = Vkm::Test::scratch() / "labeled";
    Vkm::Test::writeText(folder / "compute.shader", "layout(local_size_x = 1) in;\nvoid main() {}\n");

    const Buffer buffer("a buffer", 16);
    const Texture texture("a texture", {GL_TEXTURE_2D, GL_RGBA8, 4, 4});
    const Texture cube("a cube", {GL_TEXTURE_CUBE_MAP, GL_RGBA16F, 4, 4});
    const MultisampleTexture multisampled("a multisampled texture", GL_RGBA8, 4, 4, 4);
    const TextureView view("a view", texture, GL_SRGB8_ALPHA8, 0, 1);
    const Sampler sampler("a sampler", Sampling{});
    const FrameBuffer framebuffer("a framebuffer");
    const VertexArray array("a vertex array");
    const ComputeShader program(folder.string());
    CHECK(labelOf(GL_BUFFER, buffer.id()) == "a buffer");
    CHECK(labelOf(GL_TEXTURE, texture.id()) == "a texture");
    CHECK(labelOf(GL_TEXTURE, cube.id()) == "a cube");
    CHECK(labelOf(GL_TEXTURE, multisampled.id()) == "a multisampled texture");
    CHECK(labelOf(GL_TEXTURE, view.id()) == "a view");
    CHECK(labelOf(GL_SAMPLER, sampler.id()) == "a sampler");
    CHECK(labelOf(GL_FRAMEBUFFER, framebuffer.id()) == "a framebuffer");
    CHECK(labelOf(GL_VERTEX_ARRAY, array.id()) == "a vertex array");
    CHECK(labelOf(GL_PROGRAM, program.id()) == "labeled");
}

TEST("a name longer than the driver takes labels an object with its last characters, and stops nothing") {
    Vkm::OpenGLTest::requireContext();
    // The shortest label GL refuses: GL_MAX_LABEL_LENGTH characters, a path whose file name is at its end.
    GLint limit = 0;
    glGetIntegerv(GL_MAX_LABEL_LENGTH, &limit);
    std::string name(static_cast<size_t>(limit) - 8, 'a');
    name += "/sky.png";

    const Texture texture(name, {GL_TEXTURE_2D, GL_RGBA8, 4, 4});
    CHECK(labelOf(GL_TEXTURE, texture.id()) == name.substr(1));
}

TEST("enableGLDebugLogging turns the driver's debug output on") {
    Vkm::OpenGLTest::requireContext();
    enableGLDebugLogging();
    CHECK(glIsEnabled(GL_DEBUG_OUTPUT) == GL_TRUE);
}

TEST("each kind of texture holds the storage its shape gives") {
    Vkm::OpenGLTest::requireContext();
    const Texture flat("flat", {GL_TEXTURE_2D, GL_RG16F, 16, 8, 1, 3});
    const Texture layers("layers", {GL_TEXTURE_2D_ARRAY, GL_RGBA8, 8, 8, 5, 2});
    const Texture volume("volume", {GL_TEXTURE_3D, GL_R8, 8, 4, 16, 5});
    const Texture cube("cube", {GL_TEXTURE_CUBE_MAP, GL_RGBA16F, 8, 8, 1, 4});
    const Texture cubes("cubes", {GL_TEXTURE_CUBE_MAP_ARRAY, GL_RGBA16F, 8, 8, 3, 2});
    for (const Texture* texture : {&flat, &layers, &volume, &cube, &cubes}) {
        const TextureShape& shape = texture->shape();
        const GLuint id = texture->id();
        CHECK(parameterOf(id, GL_TEXTURE_TARGET) == static_cast<GLint>(shape.target));
        CHECK(parameterOf(id, GL_TEXTURE_IMMUTABLE_LEVELS) == static_cast<GLint>(shape.levels));
        CHECK(levelParameterOf(id, 0, GL_TEXTURE_INTERNAL_FORMAT) == static_cast<GLint>(shape.format));
        CHECK(levelParameterOf(id, 0, GL_TEXTURE_WIDTH) == static_cast<GLint>(shape.width));
    }
    CHECK(flat.width(2) == 4u);
    // A level past what a 32-bit size can be shifted by is still one texel.
    CHECK(flat.width(32) == 1u);
    CHECK(flat.height(2) == 2u);
    CHECK(flat.layers() == 1u);
    CHECK(layers.layers(1) == 5u);
    CHECK(volume.layers(0) == 16u);
    CHECK(volume.layers(4) == 1u);
    CHECK(levelParameterOf(volume.id(), 2, GL_TEXTURE_DEPTH) == 4);
    CHECK(cube.layers() == 6u);
    CHECK(cubes.layers() == 18u);
    CHECK(levelParameterOf(cubes.id(), 0, GL_TEXTURE_DEPTH) == 18);
}

TEST("a multisampled texture holds its samples, fixed in place") {
    Vkm::OpenGLTest::requireContext();
    const MultisampleTexture texture("target", GL_RGBA16F, 8, 4, 4);
    CHECK(parameterOf(texture.id(), GL_TEXTURE_TARGET) == GL_TEXTURE_2D_MULTISAMPLE);
    CHECK(levelParameterOf(texture.id(), 0, GL_TEXTURE_SAMPLES) == 4);
    CHECK(levelParameterOf(texture.id(), 0, GL_TEXTURE_FIXED_SAMPLE_LOCATIONS) == GL_TRUE);
    CHECK(texture.width() == 8u);
    CHECK(texture.samples() == 4u);
}

TEST("a texture samples as made and as last set, and a view of it as its own sampling says") {
    Vkm::OpenGLTest::requireContext();
    Sampling repeating;
    repeating.wrapS     = GL_REPEAT;
    repeating.wrapT     = GL_MIRRORED_REPEAT;
    repeating.magFilter = GL_NEAREST;
    Texture texture("texture", {GL_TEXTURE_2D, GL_RGBA8, 4, 4, 1, 3}, repeating);
    CHECK(parameterOf(texture.id(), GL_TEXTURE_WRAP_S) == GL_REPEAT);
    CHECK(parameterOf(texture.id(), GL_TEXTURE_WRAP_T) == GL_MIRRORED_REPEAT);
    CHECK(parameterOf(texture.id(), GL_TEXTURE_MAG_FILTER) == GL_NEAREST);

    texture.setSampling(trilinear(1.0f));
    CHECK(parameterOf(texture.id(), GL_TEXTURE_WRAP_S) == GL_CLAMP_TO_EDGE);
    CHECK(parameterOf(texture.id(), GL_TEXTURE_MIN_FILTER) == GL_LINEAR_MIPMAP_LINEAR);
    CHECK(texture.sampling() == trilinear(1.0f));

    TextureView view("view", texture, GL_SRGB8_ALPHA8, 1, 2, repeating);
    CHECK(parameterOf(view.id(), GL_TEXTURE_WRAP_S) == GL_REPEAT);
    CHECK(parameterOf(texture.id(), GL_TEXTURE_WRAP_S) == GL_CLAMP_TO_EDGE);
    view.setSampling(Sampling{});
    CHECK(parameterOf(view.id(), GL_TEXTURE_WRAP_S) == GL_CLAMP_TO_EDGE);

    // Behind the library's back, as nothing else may: a set of what it last set does not reach GL.
    glTextureParameteri(texture.id(), GL_TEXTURE_WRAP_S, GL_REPEAT);
    texture.setSampling(trilinear(1.0f));
    CHECK(parameterOf(texture.id(), GL_TEXTURE_WRAP_S) == GL_REPEAT);
}

TEST("a sampling set differing from the last in one field alone reaches GL") {
    Vkm::OpenGLTest::requireContext();
    Texture  texture("texture", {GL_TEXTURE_2D, GL_DEPTH_COMPONENT32F, 4, 4});
    Sampling sampling;
    sampling.wrapS = GL_REPEAT;
    texture.setSampling(sampling);
    CHECK(parameterOf(texture.id(), GL_TEXTURE_WRAP_S) == GL_REPEAT);
    sampling.wrapT = GL_REPEAT;
    texture.setSampling(sampling);
    CHECK(parameterOf(texture.id(), GL_TEXTURE_WRAP_T) == GL_REPEAT);
    sampling.wrapR = GL_REPEAT;
    texture.setSampling(sampling);
    CHECK(parameterOf(texture.id(), GL_TEXTURE_WRAP_R) == GL_REPEAT);
    sampling.minFilter = GL_NEAREST;
    texture.setSampling(sampling);
    CHECK(parameterOf(texture.id(), GL_TEXTURE_MIN_FILTER) == GL_NEAREST);
    sampling.magFilter = GL_NEAREST;
    texture.setSampling(sampling);
    CHECK(parameterOf(texture.id(), GL_TEXTURE_MAG_FILTER) == GL_NEAREST);
    sampling.compare = GL_LEQUAL;
    texture.setSampling(sampling);
    CHECK(parameterOf(texture.id(), GL_TEXTURE_COMPARE_MODE) == GL_COMPARE_REF_TO_TEXTURE);
    sampling.compare = GL_GREATER;
    texture.setSampling(sampling);
    CHECK(parameterOf(texture.id(), GL_TEXTURE_COMPARE_FUNC) == GL_GREATER);
}

TEST("a view holds the levels it is made of, its first as its level 0, in the format it reads, and every layer of any kind") {
    Vkm::OpenGLTest::requireContext();
    const Texture chain("chain", {GL_TEXTURE_2D, GL_RGBA8, 16, 8, 1, 3});
    const TextureView level("level", chain, GL_RGBA8, 2, 1);
    const TextureView srgb("srgb", chain, GL_SRGB8_ALPHA8, 0, 3);
    CHECK(parameterOf(level.id(), GL_TEXTURE_VIEW_MIN_LEVEL) == 2);
    CHECK(parameterOf(level.id(), GL_TEXTURE_VIEW_NUM_LEVELS) == 1);
    CHECK(levelParameterOf(level.id(), 0, GL_TEXTURE_WIDTH) == 4);
    CHECK(levelParameterOf(level.id(), 0, GL_TEXTURE_HEIGHT) == 2);
    CHECK(levelParameterOf(srgb.id(), 0, GL_TEXTURE_INTERNAL_FORMAT) == GL_SRGB8_ALPHA8);

    // Every layer of each kind: a cube's six faces, a cube array's six a cube, a volume's one.
    const Texture layers("layers", {GL_TEXTURE_2D_ARRAY, GL_RGBA8, 4, 4, 3, 1});
    const Texture cube("cube", {GL_TEXTURE_CUBE_MAP, GL_RGBA8, 4, 4, 1, 1});
    const Texture cubes("cubes", {GL_TEXTURE_CUBE_MAP_ARRAY, GL_RGBA8, 4, 4, 2, 1});
    const Texture volume("volume", {GL_TEXTURE_3D, GL_RGBA8, 4, 4, 4, 1});
    const TextureView whole("whole", layers, GL_SRGB8_ALPHA8, 0, 1);
    const TextureView faces("faces", cube, GL_RGBA8, 0, 1);
    const TextureView cubeFaces("cube faces", cubes, GL_RGBA8, 0, 1);
    const TextureView slices("slices", volume, GL_RGBA8, 0, 1);
    CHECK(parameterOf(whole.id(), GL_TEXTURE_VIEW_NUM_LAYERS) == 3);
    CHECK(parameterOf(faces.id(), GL_TEXTURE_VIEW_NUM_LAYERS) == 6);
    CHECK(parameterOf(cubeFaces.id(), GL_TEXTURE_VIEW_NUM_LAYERS) == 12);
    CHECK(parameterOf(slices.id(), GL_TEXTURE_VIEW_NUM_LAYERS) == 1);
    CHECK(levelParameterOf(slices.id(), 0, GL_TEXTURE_DEPTH) == 4);
}

TEST("a texture or a view samples at the anisotropy asked for, clamped to what the driver allows, and none for a filter that reads level 0 alone") {
    Vkm::OpenGLTest::requireContext();
    if (maxSupportedAnisotropy() < 4.0f) Vkm::Test::skip("the driver filters at less than 4x");
    Texture texture("texture", {GL_TEXTURE_2D_ARRAY, GL_RGBA8, 16, 16, 2, 5}, trilinear(2.0f));
    CHECK(sampledAnisotropy(texture.id()) == 2.0f);
    texture.setSampling(trilinear(1e6f));
    CHECK(sampledAnisotropy(texture.id()) == maxSupportedAnisotropy());
    CHECK(texture.sampling().maxAnisotropy == 1e6f);
    texture.setSampling(trilinear(0.5f));
    CHECK(sampledAnisotropy(texture.id()) == 1.0f);

    Sampling levelZero = trilinear(4.0f);
    levelZero.minFilter = GL_LINEAR;
    TextureView view("view", texture, GL_SRGB8_ALPHA8, 0, 5, levelZero);
    CHECK(sampledAnisotropy(view.id()) == 1.0f);
    view.setSampling(trilinear(4.0f));
    CHECK(sampledAnisotropy(view.id()) == 4.0f);
}

TEST("a sampler reads as its sampling says, and compares what it reads only when made to compare") {
    Vkm::OpenGLTest::requireContext();
    const auto parameter = [](const Sampler& sampler, GLenum name) {
        GLint value = 0;
        glGetSamplerParameteriv(sampler.id(), name, &value);
        return value;
    };
    Sampling shadow;
    shadow.compare = GL_LEQUAL;
    shadow.wrapR   = GL_REPEAT;
    const Sampler comparing("comparing", shadow);
    const Sampler reading("reading", Sampling{});
    CHECK(parameter(comparing, GL_TEXTURE_COMPARE_MODE) == GL_COMPARE_REF_TO_TEXTURE);
    CHECK(parameter(comparing, GL_TEXTURE_COMPARE_FUNC) == GL_LEQUAL);
    CHECK(parameter(comparing, GL_TEXTURE_WRAP_R) == GL_REPEAT);
    CHECK(parameter(reading, GL_TEXTURE_COMPARE_MODE) == GL_NONE);
    CHECK(parameter(reading, GL_TEXTURE_MIN_FILTER) == GL_LINEAR);

    comparing.bindSlot(4);
    GLint bound = 0;
    glGetIntegeri_v(GL_SAMPLER_BINDING, 4, &bound);
    CHECK(static_cast<GLuint>(bound) == comparing.id());
}

TEST("a texture clears a level to one value, and binds a level of an array as an image of every layer") {
    Vkm::OpenGLTest::requireContext();
    Texture layers("layers", {GL_TEXTURE_2D_ARRAY, GL_RGBA8, 2, 2, 3});
    const std::array<uint8_t, 4> gray = {9, 9, 9, 9};
    layers.clear(0, GL_RGBA, GL_UNSIGNED_BYTE, gray.data());
    std::array<uint8_t, 48> texels = {};
    glGetTextureImage(layers.id(), 0, GL_RGBA, GL_UNSIGNED_BYTE, sizeof(texels), texels.data());
    CHECK(std::count(texels.begin(), texels.end(), 9) == 48);

    layers.bindImage(2, GL_READ_ONLY);
    GLint name    = 0;
    GLint layered = GL_FALSE;
    glGetIntegeri_v(GL_IMAGE_BINDING_NAME, 2, &name);
    glGetIntegeri_v(GL_IMAGE_BINDING_LAYERED, 2, &layered);
    CHECK(static_cast<GLuint>(name) == layers.id());
    CHECK(layered == GL_TRUE);
}

TEST("a texture or a multisampled one moved from reports no size") {
    Vkm::OpenGLTest::requireContext();
    Texture texture("texture", {GL_TEXTURE_2D, GL_RGBA8, 4, 4});
    MultisampleTexture multisampled("multisampled", GL_RGBA8, 4, 4, 2);
    const Texture movedTexture(std::move(texture));
    const MultisampleTexture movedMultisampled(std::move(multisampled));
    CHECK(texture.width() == 0u);
    CHECK(texture.layers() == 0u);
    CHECK(multisampled.width() == 0u);
    CHECK(multisampled.height() == 0u);
    CHECK(movedTexture.width() == 4u);
    CHECK(movedMultisampled.width() == 4u);
}

TEST("a texture's swizzle chooses what each channel reads") {
    Vkm::OpenGLTest::requireContext();
    Texture texture("gray", {GL_TEXTURE_2D, GL_R8, 4, 4});
    texture.setSwizzle({GL_RED, GL_RED, GL_RED, GL_ONE});
    std::array<GLint, 4> swizzle = {};
    glGetTextureParameteriv(texture.id(), GL_TEXTURE_SWIZZLE_RGBA, swizzle.data());
    CHECK(swizzle == std::array<GLint, 4>{GL_RED, GL_RED, GL_RED, GL_ONE});
}

TEST("a texture, a buffer or a sampler made of what its header rules out stops the program with the library's asserts on, and with them off it is logged and holds none, GL raising no error") {
    const auto made = [](const std::function<GLuint()>& make) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            CHECK(make() == 0u);
            CHECK(glGetError() == GL_NO_ERROR);
        });
    };
    const auto texture = [](GLenum target, uint32_t width, uint32_t height, uint32_t depth, uint32_t levels) {
        return [=] { return Texture("refused", {target, GL_RGBA8, width, height, depth, levels}).id(); };
    };
    const auto multisampled = [](uint32_t width, uint32_t height, int32_t pastMost) {
        return [=] {
            // The driver's most and pastMost more, or -pastMost samples.
            GLint most = 0;
            glGetInternalformativ(GL_TEXTURE_2D_MULTISAMPLE, GL_RGBA8, GL_SAMPLES, 1, &most);
            const auto samples = static_cast<uint32_t>(pastMost > 0 ? most + pastMost : -pastMost);
            return MultisampleTexture("refused", GL_RGBA8, width, height, samples).id();
        };
    };
    Vkm::OpenGLTest::requireChildContext();

    // A 4x4 texture's chain holds three levels; a 4x4x8 volume's four.
    CHECK(made(texture(GL_TEXTURE_2D, 4, 4, 1, 4)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_2D, 4, 4, 1, 0)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_2D_ARRAY, 4, 4, 2, 4)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_CUBE_MAP, 4, 4, 1, 4)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_CUBE_MAP_ARRAY, 4, 4, 1, 4)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_3D, 4, 4, 8, 5)) == REFUSED);

    // No size, no layer, no depth or no cube: no texel to store; no texel or samples past the driver's for a multisampled one.
    CHECK(made(texture(GL_TEXTURE_2D, 0, 4, 1, 1)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_2D, 4, 0, 1, 1)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_2D_ARRAY, 4, 4, 0, 1)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_3D, 4, 4, 0, 1)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_CUBE_MAP_ARRAY, 4, 4, 0, 1)) == REFUSED);
    CHECK(made(multisampled(0, 4, -4)) == REFUSED);
    CHECK(made(multisampled(4, 0, -4)) == REFUSED);
    CHECK(made(multisampled(4, 4, 0)) == REFUSED);
    CHECK(made(multisampled(4, 4, 1)) == REFUSED);
    CHECK(made([] { return Buffer("refused", 0).id(); }) == REFUSED);
    CHECK(made([] { return static_cast<GLuint>(ReadbackBuffer("refused", 0).size()); }) == REFUSED);

    // A shape no Texture has: a multisampled kind, a cube of unequal sides, a 2D texture or a cube with depth.
    CHECK(made(texture(GL_TEXTURE_2D_MULTISAMPLE, 4, 4, 1, 1)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_CUBE_MAP, 4, 2, 1, 1)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_CUBE_MAP_ARRAY, 4, 2, 1, 1)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_2D, 4, 4, 2, 1)) == REFUSED);
    CHECK(made(texture(GL_TEXTURE_CUBE_MAP, 4, 4, 2, 1)) == REFUSED);

    // A sampling one Sampling names not: a wrap, a magnifying filter of the mip chain, a compare.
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
    CHECK(made([] {
        Sampling sampling;
        sampling.compare = GL_RED;
        const Texture viewed("viewed", {GL_TEXTURE_2D, GL_RGBA8, 4, 4});
        return TextureView("refused", viewed, GL_RGBA8, 0, 1, sampling).id();
    }) == REFUSED);

    // A degree of anisotropy not finite, for a filter that reads the mip chain or level 0 alone.
    CHECK(made([] {
        return Texture("refused", {GL_TEXTURE_2D, GL_RGBA8, 4, 4, 1, 3}, trilinear(NAN_DEGREE)).id();
    }) == REFUSED);
    CHECK(made([] { return Sampler("refused", trilinear(NAN_DEGREE)).id(); }) == REFUSED);
    CHECK(made([] {
        Sampling levelZero;
        levelZero.maxAnisotropy = NAN_DEGREE;
        return Sampler("refused", levelZero).id();
    }) == REFUSED);
    CHECK(made([] {
        const Texture viewed("viewed", {GL_TEXTURE_2D, GL_RGBA8, 4, 4, 1, 3});
        return TextureView("refused", viewed, GL_RGBA8, 0, 3, trilinear(INFINITE_DEGREE)).id();
    }) == REFUSED);

    CHECK(Vkm::Test::countInLog("whose chain holds") == 6);
    CHECK(Vkm::Test::countInLog("has no texel to store") == 5);
    CHECK(Vkm::Test::countInLog("samples not 1 to the") == 4);
    CHECK(Vkm::Test::countInLog("made of no bytes") == 2);
    CHECK(Vkm::Test::countInLog("which no Texture is") == 1);
    CHECK(Vkm::Test::countInLog("faces") == 2);
    CHECK(Vkm::Test::countInLog("2 deep") == 2);
    CHECK(Vkm::Test::countInLog("one Sampling names not") == 6);
    CHECK(Vkm::Test::countInLog("not a finite degree") == 4);
}

TEST("a sampling set that one Sampling names not, or at a degree of anisotropy not finite, stops the program with the library's asserts on, and with them off it is logged and the texture and its view sample as before") {
    Vkm::OpenGLTest::requireChildContext();
    const auto set = [](bool onView, const Sampling& wrong) {
        return Vkm::Test::inChild([onView, wrong] {
            Vkm::OpenGLTest::requireContext();
            Texture     texture("texture", {GL_TEXTURE_2D, GL_RGBA8, 4, 4});
            TextureView view("view", texture, GL_RGBA8, 0, 1);
            if (onView) view.setSampling(wrong);
            else        texture.setSampling(wrong);
            CHECK(texture.sampling() == Sampling{});
            CHECK(view.sampling() == Sampling{});
            CHECK(parameterOf(texture.id(), GL_TEXTURE_MIN_FILTER) == GL_LINEAR);
            CHECK(parameterOf(view.id(), GL_TEXTURE_MIN_FILTER) == GL_LINEAR);
        });
    };
    Sampling unnamed;
    unnamed.minFilter = GL_RED;
    const Sampling unbounded = trilinear(NAN_DEGREE);
    CHECK(set(false, unnamed) == REFUSED);
    CHECK(set(true, unnamed) == REFUSED);
    CHECK(set(false, unbounded) == REFUSED);
    CHECK(set(true, unbounded) == REFUSED);
    CHECK(Vkm::Test::countInLog("one Sampling names not") == 2);
    CHECK(Vkm::Test::countInLog("not a finite degree") == 2);
}

TEST("a swizzle of what is not a channel, GL_ZERO or GL_ONE stops the program with the library's asserts on, and with them off it is logged and the texture reads as before") {
    Vkm::OpenGLTest::requireChildContext();
    const Vkm::Test::Ended ended = Vkm::Test::inChild([] {
        Vkm::OpenGLTest::requireContext();
        Texture texture("texture", {GL_TEXTURE_2D, GL_RGBA8, 4, 4});
        texture.setSwizzle({GL_RED, GL_GREEN, GL_TEXTURE_2D, GL_ALPHA});
        CHECK(parameterOf(texture.id(), GL_TEXTURE_SWIZZLE_B) == GL_BLUE);
        CHECK(glGetError() == GL_NO_ERROR);
    });
    CHECK(ended == REFUSED);
    CHECK(Vkm::Test::countInLog("not each a channel, GL_ZERO or GL_ONE") == 1);
}

TEST("an object handed no name stops the program with the library's asserts on, and with them off it is logged and answers no, keeping the name it held, so load() loads once it goes") {
    Vkm::OpenGLTest::requireChildContext();
    const Vkm::Test::Ended ended = Vkm::Test::inChild([] {
        Vkm::OpenGLTest::requireContext();
        {
            GLuint name = 0;
            glCreateBuffers(1, &name);
            Handed buffer;
            REQUIRE(buffer.hand(name));
            CHECK(!buffer.hand(0));
            CHECK(buffer.id() == name);
        }
        CHECK(load(eglGetProcAddress).ok);
    });
    CHECK(ended == REFUSED);
    CHECK(Vkm::Test::countInLog("a GL object handed no name, as GL makes with no context current") == 1);
}
