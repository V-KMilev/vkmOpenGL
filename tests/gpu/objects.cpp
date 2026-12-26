// How objects are made, moved, labeled and refused, and how textures, views and samplers sample.

#include <array>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <utility>

#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/buffer/readback_buffer.h"
#include "vkm_opengl/core/debug.h"
#include "vkm_opengl/core/gl.h"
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

std::string labelOf(GLenum identifier, GLuint name) {
    // Room for the longest label that the driver keeps, and the NUL after it.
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

constexpr float INFINITE_DEGREE = std::numeric_limits<float>::infinity();

Sampling trilinear(float anisotropy) {
    Sampling sampling;
    sampling.minFilter     = GL_LINEAR_MIPMAP_LINEAR;
    sampling.maxAnisotropy = anisotropy;
    return sampling;
}

} // namespace

TEST("an object made by default, or moved from, is empty and deletes nothing") {
    Vkm::OpenGLTest::requireContext();
    std::optional<Buffer> from(std::in_place, "from", 16u);
    const uint32_t name = from->id();
    Buffer to(std::move(*from));
    CHECK(from->size() == 0u);
    CHECK(!from->span());
    CHECK(to.id() == name);
    CHECK(to.size() == 16u);
    from.reset();
    CHECK(glIsBuffer(name) == GL_TRUE);

    // An object that is assigned to deletes the name it held.
    Buffer assigned("assigned", 16);
    const uint32_t replaced = assigned.id();
    assigned = std::move(to);
    CHECK(to.id() == 0u);
    CHECK(assigned.id() == name);
    CHECK(glIsBuffer(replaced) == GL_FALSE);
    CHECK(glIsBuffer(name) == GL_TRUE);
    CHECK(Buffer().id() == 0u);
    CHECK(VertexArray().id() == 0u);
    CHECK(TextureView().id() == 0u);

    Texture texture("texture", {GL_TEXTURE_2D, GL_RGBA8, 4, 4});
    Texture noTexture;
    const Texture movedTexture(std::move(texture));
    CHECK(movedTexture.width() == 4u);
    for (const Texture* empty : {&noTexture, &texture}) {
        CHECK(empty->id() == 0u);
        CHECK(empty->width() == 0u);
        CHECK(empty->layers() == 0u);
    }

    MultisampleTexture multisampled("multisampled", GL_RGBA8, 4, 4, 2);
    MultisampleTexture noMultisampled;
    const MultisampleTexture movedMultisampled(std::move(multisampled));
    CHECK(movedMultisampled.width() == 4u);
    for (const MultisampleTexture* empty : {&noMultisampled, &multisampled}) {
        CHECK(empty->id() == 0u);
        CHECK(empty->width() == 0u);
        CHECK(empty->height() == 0u);
    }

    ReadbackBuffer readback("readback", 64);
    ReadbackBuffer movedReadback(std::move(readback));
    ReadbackBuffer assignedReadback("assigned", 16);
    ReadbackBuffer noReadback;
    assignedReadback = std::move(movedReadback);
    CHECK(assignedReadback.size() == 64u);
    for (const ReadbackBuffer* empty : {&noReadback, &readback, &movedReadback}) {
        CHECK(empty->size() == 0u);
        CHECK(empty->data() == nullptr);
    }
    CHECK(glGetError() == GL_NO_ERROR);
}

TEST("every kind of object is labeled with the name that it is given") {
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

TEST("enableGLDebugLogging() turns on the driver's debug output and logs its messages") {
    Vkm::OpenGLTest::requireContext();
    enableGLDebugLogging();
    CHECK(glIsEnabled(GL_DEBUG_OUTPUT) == GL_TRUE);

    const char* const message = "a message of the test";
    glDebugMessageInsert(GL_DEBUG_SOURCE_APPLICATION, GL_DEBUG_TYPE_ERROR, 7, GL_DEBUG_SEVERITY_HIGH, -1, message);
    glFinish();
    // The driver may report it from a thread of its own, after the call.
    WAIT_FOR(Vkm::Test::countInLog(message) > 0);
    CHECK(Vkm::Test::countInLog("[APPLICATION/ERROR/HIGH][ID:7] a message of the test") == 1);
}

TEST("each kind of texture has the storage that it asks for") {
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
    // A 32-bit size cannot be shifted by 32.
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

    const MultisampleTexture samples("samples", GL_RGBA16F, 8, 4, 4);
    CHECK(parameterOf(samples.id(), GL_TEXTURE_TARGET) == GL_TEXTURE_2D_MULTISAMPLE);
    CHECK(levelParameterOf(samples.id(), 0, GL_TEXTURE_SAMPLES) == 4);
    CHECK(levelParameterOf(samples.id(), 0, GL_TEXTURE_FIXED_SAMPLE_LOCATIONS) == GL_TRUE);
    CHECK(samples.width() == 8u);
    CHECK(samples.samples() == 4u);
}

TEST("a texture, a view and a sampler each sample as they were last set") {
    Vkm::OpenGLTest::requireContext();
    // One field changes at a time, so that each alone reaches OpenGL.
    struct Row {
        GLenum Sampling::* field;
        GLenum             value;
        GLenum             parameter;
        GLint              read;
    };
    const Row rows[] = {
        {&Sampling::wrapS, GL_MIRRORED_REPEAT, GL_TEXTURE_WRAP_S, GL_MIRRORED_REPEAT},
        {&Sampling::wrapT, GL_CLAMP_TO_BORDER, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER},
        {&Sampling::wrapR, GL_MIRRORED_REPEAT, GL_TEXTURE_WRAP_R, GL_MIRRORED_REPEAT},
        {&Sampling::minFilter, GL_NEAREST, GL_TEXTURE_MIN_FILTER, GL_NEAREST},
        {&Sampling::magFilter, GL_NEAREST, GL_TEXTURE_MAG_FILTER, GL_NEAREST},
        {&Sampling::compare, GL_LEQUAL, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE},
        {&Sampling::compare, GL_GREATER, GL_TEXTURE_COMPARE_FUNC, GL_GREATER},
        {&Sampling::compare, GL_NONE, GL_TEXTURE_COMPARE_MODE, GL_NONE},
    };
    Texture depth("depth", {GL_TEXTURE_2D, GL_DEPTH_COMPONENT32F, 4, 4});
    Sampling sampling;
    for (const Row& row : rows) {
        std::printf("  parameter 0x%x\n", row.parameter);
        sampling.*row.field = row.value;
        depth.setSampling(sampling);
        CHECK(depth.sampling() == sampling);
        CHECK(parameterOf(depth.id(), row.parameter) == row.read);
        const Texture made("made", depth.shape(), sampling);
        CHECK(parameterOf(made.id(), row.parameter) == row.read);
        const Sampler sampler("sampler", sampling);
        GLint read = 0;
        glGetSamplerParameteriv(sampler.id(), row.parameter, &read);
        CHECK(read == row.read);
    }

    // Set without the library's knowledge, so its own repeated set makes no GL call.
    glTextureParameteri(depth.id(), GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    depth.setSampling(sampling);
    CHECK(parameterOf(depth.id(), GL_TEXTURE_WRAP_S) == GL_CLAMP_TO_BORDER);

    Texture texture("texture", {GL_TEXTURE_2D_ARRAY, GL_RGBA8, 16, 16, 2, 5});
    TextureView view("view", texture, GL_SRGB8_ALPHA8, 0, 5, sampling);
    CHECK(parameterOf(view.id(), GL_TEXTURE_WRAP_S) == GL_MIRRORED_REPEAT);
    CHECK(parameterOf(texture.id(), GL_TEXTURE_WRAP_S) == GL_CLAMP_TO_EDGE);
    view.setSampling(Sampling{});
    CHECK(parameterOf(view.id(), GL_TEXTURE_WRAP_S) == GL_CLAMP_TO_EDGE);
    texture.setSwizzle({GL_RED, GL_RED, GL_RED, GL_ONE});
    std::array<GLint, 4> swizzle = {};
    glGetTextureParameteriv(texture.id(), GL_TEXTURE_SWIZZLE_RGBA, swizzle.data());
    CHECK(swizzle == std::array<GLint, 4>{GL_RED, GL_RED, GL_RED, GL_ONE});

    // An empty sampler unbinds the one that the unit held, and an empty texture keeps what it is set to.
    const Sampler sampler("sampler", sampling);
    const auto bound = [] {
        GLint name = -1;
        glGetIntegeri_v(GL_SAMPLER_BINDING, 4, &name);
        return static_cast<GLuint>(name);
    };
    sampler.bindSlot(4);
    CHECK(bound() == sampler.id());
    Sampler().bindSlot(4);
    CHECK(bound() == 0u);
    Texture noTexture;
    TextureView noView;
    noTexture.setSampling(sampling);
    noView.setSampling(sampling);
    CHECK(noTexture.sampling() == sampling);
    CHECK(noView.sampling() == sampling);
    CHECK(glGetError() == GL_NO_ERROR);

    if (maxSupportedAnisotropy() < 4.0f) Vkm::Test::skip("the driver filters at less than 4x");
    texture.setSampling(trilinear(2.0f));
    CHECK(sampledAnisotropy(texture.id()) == 2.0f);
    texture.setSampling(trilinear(1e6f));
    CHECK(sampledAnisotropy(texture.id()) == maxSupportedAnisotropy());
    CHECK(texture.sampling().maxAnisotropy == 1e6f);
    texture.setSampling(trilinear(0.5f));
    CHECK(sampledAnisotropy(texture.id()) == 1.0f);
    view.setSampling(trilinear(4.0f));
    CHECK(sampledAnisotropy(view.id()) == 4.0f);
    Sampling levelZero = trilinear(4.0f);
    levelZero.minFilter = GL_LINEAR;
    view.setSampling(levelZero);
    CHECK(sampledAnisotropy(view.id()) == 1.0f);
}

TEST("a view has the levels and the format it is made with, for every layer of its texture") {
    Vkm::OpenGLTest::requireContext();
    const Texture chain("chain", {GL_TEXTURE_2D, GL_RGBA8, 16, 8, 1, 3});
    const TextureView level("level", chain, GL_RGBA8, 2, 1);
    const TextureView srgb("srgb", chain, GL_SRGB8_ALPHA8, 0, 3);
    CHECK(parameterOf(level.id(), GL_TEXTURE_VIEW_MIN_LEVEL) == 2);
    CHECK(parameterOf(level.id(), GL_TEXTURE_VIEW_NUM_LEVELS) == 1);
    CHECK(levelParameterOf(level.id(), 0, GL_TEXTURE_WIDTH) == 4);
    CHECK(levelParameterOf(level.id(), 0, GL_TEXTURE_HEIGHT) == 2);
    CHECK(levelParameterOf(srgb.id(), 0, GL_TEXTURE_INTERNAL_FORMAT) == GL_SRGB8_ALPHA8);

    // A cube has six layers, and a cube array six for each cube. A 3D texture counts as one.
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

TEST("a multisampled texture or a view made from values that its header rules out is refused") {
    const auto made = [](const std::function<GLuint()>& make) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            CHECK(make() == 0u);
            CHECK(glGetError() == GL_NO_ERROR);
        });
    };
    const auto multisampled = [](uint32_t width, uint32_t height, int32_t pastMost) {
        return [=] {
            // A positive pastMost asks for that many samples more than the driver takes. A negative one asks for -pastMost samples.
            GLint most = 0;
            glGetInternalformativ(GL_TEXTURE_2D_MULTISAMPLE, GL_RGBA8, GL_SAMPLES, 1, &most);
            const auto samples = static_cast<uint32_t>(pastMost > 0 ? most + pastMost : -pastMost);
            return MultisampleTexture("refused", GL_RGBA8, width, height, samples).id();
        };
    };
    Vkm::OpenGLTest::requireChildContext();

    // Two have no texel to store, and one asks for more samples than the driver takes.
    CHECK(made(multisampled(0, 4, -4)) == REFUSED);
    CHECK(made(multisampled(4, 0, -4)) == REFUSED);
    CHECK(made(multisampled(4, 4, 0)) == REFUSED);
    CHECK(made(multisampled(4, 4, 1)) == REFUSED);

    // A view's sampling, which Sampling does not list, and which is not finite.
    CHECK(made([] {
        Sampling sampling;
        sampling.compare = GL_RED;
        const Texture viewed("viewed", {GL_TEXTURE_2D, GL_RGBA8, 4, 4});
        return TextureView("refused", viewed, GL_RGBA8, 0, 1, sampling).id();
    }) == REFUSED);
    CHECK(made([] {
        const Texture viewed("viewed", {GL_TEXTURE_2D, GL_RGBA8, 4, 4, 1, 3});
        return TextureView("refused", viewed, GL_RGBA8, 0, 3, trilinear(INFINITE_DEGREE)).id();
    }) == REFUSED);

    CHECK(Vkm::Test::countInLog("samples not 1 to the") == 4);
    CHECK(Vkm::Test::countInLog("one Sampling names not") == 1);
    CHECK(Vkm::Test::countInLog("not a finite degree") == 1);
}
