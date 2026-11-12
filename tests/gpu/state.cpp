// What the pipeline state's sets and a framebuffer's clears and blits set, read back from GL.

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>

#include <glm/glm.hpp>

#include "vkm_opengl/core/context.h"
#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/target/frame_buffer.h"
#include "vkm_opengl/texture/multisample_texture.h"
#include "vkm_opengl/texture/texture.h"

#include "gpu/context.h"
#include "refused.h"
#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

using namespace Vkm::OpenGL;
using Vkm::OpenGLTest::REFUSED;

namespace {

GLint integerOf(GLenum name) {
    GLint value = 0;
    glGetIntegerv(name, &value);
    return value;
}

GLfloat floatOf(GLenum name) {
    GLfloat value = 0.0f;
    glGetFloatv(name, &value);
    return value;
}

GLint polygonMode() {
    // Core answers it as two values, the front's and the back's, alike.
    GLint modes[2] = {};
    glGetIntegerv(GL_POLYGON_MODE, modes);
    return modes[0];
}

constexpr GLenum MULTISAMPLE_COVERAGE_MODES_NV   = 0x8E12;  ///< NV_framebuffer_multisample_coverage's list of modes, two values a mode: past what the 4.5 loader names.
constexpr GLenum SUPPORTED_MULTISAMPLE_MODES_AMD = 0x91B7;  ///< AMD_framebuffer_multisample_advanced's list of modes, three values a mode: likewise.

int g_asked = 0;  ///< How many times asking() was called in the driver's place.

// In the driver's place: a test sees whether it would have been asked.
void GLAD_API_PTR asking(GLenum, GLint*) {
    ++g_asked;
}

std::array<uint8_t, 16> texelsOf(const Texture& texture, GLenum format = GL_RGBA) {
    std::array<uint8_t, 16> texels = {};
    glGetTextureImage(texture.id(), 0, format, GL_UNSIGNED_BYTE, sizeof(texels), texels.data());
    return texels;
}

} // namespace

TEST("the window is a framebuffer made by default: it binds, clears and takes a blit as any other does, and each set of its draw and read buffers reaches GL") {
    Vkm::OpenGLTest::requireDefaultFramebuffer(2, 2);
    FrameBuffer window;
    FrameBuffer drawn("drawn");
    const Texture green("green", {GL_TEXTURE_2D, GL_RGBA8, 2, 2});
    drawn.attach(GL_COLOR_ATTACHMENT0, green);
    drawn.clearColor(0, glm::vec4(0.0f, 1.0f, 0.0f, 1.0f));
    CHECK(window.id() == 0u);
    drawn.bind();
    window.bind();
    CHECK(integerOf(GL_DRAW_FRAMEBUFFER_BINDING) == 0);
    CHECK(integerOf(GL_READ_FRAMEBUFFER_BINDING) == 0);

    const auto pixel = [] {
        uint8_t rgba[4] = {};
        glReadnPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, sizeof(rgba), rgba);
        return glm::ivec4(rgba[0], rgba[1], rgba[2], rgba[3]);
    };
    window.clearColor(0, glm::vec4(1.0f, 0.0f, 1.0f, 1.0f));
    CHECK(pixel() == glm::ivec4(255, 0, 255, 255));
    FrameBuffer::blit(drawn, window, 0, 0, 2, 2, 0, 0, 2, 2, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    CHECK(pixel() == glm::ivec4(0, 255, 0, 255));

    // Its draw and read buffers are not remembered: every one made by default, or moved from, is this one.
    const GLenum buffer = static_cast<GLenum>(integerOf(GL_DRAW_BUFFER0));
    FrameBuffer other;
    window.setDrawBuffer(buffer);
    other.setDrawBuffer(GL_NONE);
    window.setDrawBuffer(buffer);
    CHECK(integerOf(GL_DRAW_BUFFER0) == static_cast<GLint>(buffer));
    window.setReadBuffer(buffer);
    other.setReadBuffer(GL_NONE);
    window.setReadBuffer(buffer);
    CHECK(integerOf(GL_READ_BUFFER) == static_cast<GLint>(buffer));
    drawn.setReadBuffer(GL_NONE);
    const FrameBuffer taken(std::move(drawn));
    drawn.setReadBuffer(GL_NONE);
    CHECK(integerOf(GL_READ_BUFFER) == GL_NONE);
}

TEST("a texture attached to the window, a level, a layer or a multisampled one, attaches nothing, and stops the program with the library's asserts on") {
    enum class Target { Own, Window };
    enum class Kind { Level, Layer, Multisampled };
    const auto attach = [](Target target, Kind kind) {
        return Vkm::Test::inChild([target, kind] {
            Vkm::OpenGLTest::requireContext();
            const Texture array("array", {GL_TEXTURE_2D_ARRAY, GL_RGBA8, 2, 2, 2});
            const MultisampleTexture multisampled("multisampled", GL_RGBA8, 2, 2, 2);
            FrameBuffer framebuffer = target == Target::Window ? FrameBuffer() : FrameBuffer("own");
            if (kind == Kind::Level) framebuffer.attach(GL_COLOR_ATTACHMENT0, array);
            if (kind == Kind::Layer) framebuffer.attachLayer(GL_COLOR_ATTACHMENT0, array, 0, 1);
            if (kind == Kind::Multisampled) framebuffer.attach(GL_COLOR_ATTACHMENT0, multisampled);
            // Nothing reaches GL, which would refuse it.
            CHECK(glGetError() == GL_NO_ERROR);
        });
    };
    Vkm::OpenGLTest::requireChildContext();
    for (const Kind kind : {Kind::Level, Kind::Layer, Kind::Multisampled}) {
        REQUIRE(attach(Target::Own, kind) == Vkm::Test::Ended::Returned);
        CHECK(attach(Target::Window, kind) == REFUSED);
    }
    CHECK(Vkm::Test::countInLog("the window's framebuffer holds no texture") == 3);
}

TEST("setDefaultState sets the caller's depth comparison and culled faces, and the rest as passes start") {
    Vkm::OpenGLTest::requireContext();
    setBlending(true);
    setFaceCulling(true);
    setCullFace(GL_FRONT);
    setScissorTest(true);

    setDefaultState(GL_GEQUAL, GL_NONE);
    CHECK(glIsEnabled(GL_DEPTH_TEST) == GL_TRUE);
    CHECK(integerOf(GL_DEPTH_FUNC) == GL_GEQUAL);
    CHECK(glIsEnabled(GL_CULL_FACE) == GL_FALSE);
    CHECK(integerOf(GL_CULL_FACE_MODE) == GL_BACK);
    CHECK(glIsEnabled(GL_BLEND) == GL_FALSE);
    CHECK(glIsEnabled(GL_SCISSOR_TEST) == GL_FALSE);

    setDefaultState(GL_LESS, GL_FRONT);
    CHECK(integerOf(GL_DEPTH_FUNC) == GL_LESS);
    CHECK(glIsEnabled(GL_CULL_FACE) == GL_TRUE);
    CHECK(integerOf(GL_CULL_FACE_MODE) == GL_FRONT);
}

TEST("setDefaultState writes every channel and depth, and turns off what a pass sets alone") {
    Vkm::OpenGLTest::requireContext();
    setColorMask(false, false, false, false);
    setDepthWrite(false);
    setFrontFace(GL_CW);
    setBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    setPolygonMode(GL_LINE);
    setPolygonOffset(GL_FILL, true, 1.0f, 2.0f);
    setPolygonOffset(GL_LINE, true);
    setPolygonOffset(GL_POINT, true);
    setAlphaToCoverage(true);
    setDepthClamp(true);

    setDefaultState(GL_LESS, GL_BACK);
    GLboolean mask[4] = {};
    glGetBooleanv(GL_COLOR_WRITEMASK, mask);
    CHECK(mask[0] == GL_TRUE);
    CHECK(mask[3] == GL_TRUE);
    CHECK(integerOf(GL_DEPTH_WRITEMASK) == GL_TRUE);
    CHECK(integerOf(GL_FRONT_FACE) == GL_CCW);
    CHECK(integerOf(GL_BLEND_SRC_RGB) == GL_ONE);
    CHECK(integerOf(GL_BLEND_DST_RGB) == GL_ZERO);
    CHECK(polygonMode() == GL_FILL);
    CHECK(glIsEnabled(GL_POLYGON_OFFSET_FILL) == GL_FALSE);
    CHECK(glIsEnabled(GL_POLYGON_OFFSET_LINE) == GL_FALSE);
    CHECK(glIsEnabled(GL_POLYGON_OFFSET_POINT) == GL_FALSE);
    CHECK(glIsEnabled(GL_SAMPLE_ALPHA_TO_COVERAGE) == GL_FALSE);
    CHECK(glIsEnabled(GL_DEPTH_CLAMP) == GL_FALSE);
}

TEST("each raster set reaches GL: winding, polygon mode and offset, coverage, clamp, clip control, seamless cubes, viewport") {
    Vkm::OpenGLTest::requireContext();
    setFrontFace(GL_CW);
    CHECK(integerOf(GL_FRONT_FACE) == GL_CW);
    CHECK(frontFace() == GL_CW);
    setPolygonMode(GL_LINE);
    CHECK(polygonMode() == GL_LINE);
    setPolygonOffset(GL_LINE, true, 1.5f, 2.5f);
    CHECK(glIsEnabled(GL_POLYGON_OFFSET_LINE) == GL_TRUE);
    CHECK(floatOf(GL_POLYGON_OFFSET_FACTOR) == 1.5f);
    CHECK(floatOf(GL_POLYGON_OFFSET_UNITS) == 2.5f);
    setAlphaToCoverage(true);
    CHECK(glIsEnabled(GL_SAMPLE_ALPHA_TO_COVERAGE) == GL_TRUE);
    setDepthClamp(true);
    CHECK(glIsEnabled(GL_DEPTH_CLAMP) == GL_TRUE);
    setClipControl(GL_UPPER_LEFT, GL_ZERO_TO_ONE);
    CHECK(integerOf(GL_CLIP_ORIGIN) == GL_UPPER_LEFT);
    CHECK(integerOf(GL_CLIP_DEPTH_MODE) == GL_ZERO_TO_ONE);
    setSeamlessCubes(true);
    CHECK(glIsEnabled(GL_TEXTURE_CUBE_MAP_SEAMLESS) == GL_TRUE);
    setViewport(1, 2, 3, 4);
    std::array<GLint, 4> viewport = {};
    glGetIntegerv(GL_VIEWPORT, viewport.data());
    CHECK(viewport == std::array<GLint, 4>{1, 2, 3, 4});
}

TEST("a color mask set for one draw buffer is undone by the next set for every buffer, even one as last set") {
    Vkm::OpenGLTest::requireContext();
    setColorMask(1, false, false, false, false);
    setColorMask(true, true, true, true);
    GLboolean mask[4] = {};
    glGetBooleani_v(GL_COLOR_WRITEMASK, 1, mask);
    CHECK(mask[0] == GL_TRUE);
    CHECK(mask[1] == GL_TRUE);
    CHECK(mask[2] == GL_TRUE);
    CHECK(mask[3] == GL_TRUE);
}

TEST("a state set as it was last set goes no further") {
    Vkm::OpenGLTest::requireContext();
    setBlending(true);
    setDepthFunc(GL_GEQUAL);

    // Behind the library's back, as nothing else may: a set of what it last set does not reach GL.
    glDisable(GL_BLEND);
    glDepthFunc(GL_LESS);
    setBlending(true);
    setDepthFunc(GL_GEQUAL);
    CHECK(glIsEnabled(GL_BLEND) == GL_FALSE);
    CHECK(integerOf(GL_DEPTH_FUNC) == GL_LESS);
}

TEST("a set differing from the last in one value alone reaches GL: a blend factor, a mask's channel, an offset's factor or units") {
    Vkm::OpenGLTest::requireContext();
    setBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    setBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    CHECK(integerOf(GL_BLEND_SRC_RGB) == GL_ONE);
    setBlendFunc(GL_ONE, GL_ONE);
    CHECK(integerOf(GL_BLEND_DST_RGB) == GL_ONE);

    // From every channel written, one more turned off a set: only the channel turned off changes.
    std::array<bool, 4> mask = {true, true, true, true};
    setColorMask(mask[0], mask[1], mask[2], mask[3]);
    for (size_t channel = 0; channel < mask.size(); ++channel) {
        mask[channel] = false;
        setColorMask(mask[0], mask[1], mask[2], mask[3]);
        GLboolean written[4] = {};
        glGetBooleanv(GL_COLOR_WRITEMASK, written);
        CHECK(written[channel] == GL_FALSE);
    }

    setPolygonOffset(GL_FILL, true, 1.0f, 1.0f);
    setPolygonOffset(GL_FILL, true, 2.0f, 1.0f);
    CHECK(floatOf(GL_POLYGON_OFFSET_FACTOR) == 2.0f);
    setPolygonOffset(GL_FILL, true, 2.0f, 3.0f);
    CHECK(floatOf(GL_POLYGON_OFFSET_UNITS) == 3.0f);
}

TEST("a context loaded after the first starts with nothing remembered: a state set in the old one, set again, reaches the new") {
    Vkm::OpenGLTest::requireContext();
    setBlending(true);
    Vkm::OpenGLTest::requireNewContext();
    setBlending(true);
    CHECK(glIsEnabled(GL_BLEND) == GL_TRUE);
}

TEST("integer answers each name it takes as GL does: the limits a host checks as it starts, and GL_VIEWPORT's first value") {
    Vkm::OpenGLTest::requireContext();
    const GLenum limits[] = {
        GL_MAX_TEXTURE_SIZE,
        GL_MAX_TEXTURE_IMAGE_UNITS,
        GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS,
        GL_MAX_COMPUTE_TEXTURE_IMAGE_UNITS,
        GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS,
        GL_MAX_COLOR_TEXTURE_SAMPLES,
        GL_MAX_DEPTH_TEXTURE_SAMPLES,
    };
    for (const GLenum limit : limits) {
        const GLint value = integerOf(limit);
        CHECK(value > 0);
        CHECK(integer(limit) == value);
    }
    setViewport(5, 6, 7, 8);
    CHECK(integer(GL_VIEWPORT) == 5);
}

TEST("integer asked for a name it does not take, a list as long as the driver makes it or any other, stops the program with the library's asserts on, and with them off answers 0, logged, the driver not asked") {
    Vkm::OpenGLTest::requireChildContext();
    // Lists of formats and of multisample modes, a limit it does not take, and no name GL has.
    const GLenum refused[] = {
        GL_COMPRESSED_TEXTURE_FORMATS,
        GL_PROGRAM_BINARY_FORMATS,
        GL_SHADER_BINARY_FORMATS,
        SUPPORTED_MULTISAMPLE_MODES_AMD,
        MULTISAMPLE_COVERAGE_MODES_NV,
        GL_MAX_3D_TEXTURE_SIZE,
        0xFFFF,
    };
    for (const GLenum name : refused) {
        const Vkm::Test::Ended ended = Vkm::Test::inChild([name] {
            Vkm::OpenGLTest::requireContext();
            glad_glGetIntegerv = asking;
            CHECK(integer(name) == 0);
            CHECK(g_asked == 0);
        });
        CHECK(ended == REFUSED);
    }
    const std::string said = ") asks for a name it does not take";
    for (const char* asked : {"0x86a3", "0x87ff", "0x8df8", "0x91b7", "0x8e12", "0x8073", "0xffff"}) {
        CHECK(Vkm::Test::countInLog("integer(" + std::string(asked) + said) == 1);
    }
}

TEST("a polygon offset for a mode but GL_FILL, GL_LINE and GL_POINT stops the program with the library's asserts on, and with them off it is logged and nothing is set: no factor, no units, no mode's offset turned on or off") {
    Vkm::OpenGLTest::requireChildContext();
    const Vkm::Test::Ended ended = Vkm::Test::inChild([] {
        Vkm::OpenGLTest::requireContext();
        setPolygonOffset(GL_LINE, true, 1.0f, 1.0f);
        setPolygonOffset(GL_TRIANGLES, true, 2.0f, 3.0f);
        CHECK(floatOf(GL_POLYGON_OFFSET_FACTOR) == 1.0f);
        CHECK(floatOf(GL_POLYGON_OFFSET_UNITS) == 1.0f);
        CHECK(glIsEnabled(GL_POLYGON_OFFSET_FILL) == GL_FALSE);
        CHECK(glIsEnabled(GL_POLYGON_OFFSET_LINE) == GL_TRUE);
        CHECK(glIsEnabled(GL_POLYGON_OFFSET_POINT) == GL_FALSE);
    });
    CHECK(ended == REFUSED);
    CHECK(Vkm::Test::countInLog("a polygon offset is for GL_FILL, GL_LINE or GL_POINT, not 0x4") == 1);
}

TEST("a culled face, a winding, a polygon mode, a clip control or a default state's culling its header rules out stops the program with the library's asserts on, and with them off it is logged and nothing is set") {
    const auto set = [](const std::function<void()>& refused) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireContext();
            refused();
            CHECK(integerOf(GL_CULL_FACE_MODE) == GL_BACK);
            CHECK(integerOf(GL_FRONT_FACE) == GL_CCW);
            CHECK(polygonMode() == GL_FILL);
            CHECK(integerOf(GL_CLIP_ORIGIN) == GL_LOWER_LEFT);
            CHECK(integerOf(GL_CLIP_DEPTH_MODE) == GL_NEGATIVE_ONE_TO_ONE);
            CHECK(glIsEnabled(GL_DEPTH_TEST) == GL_FALSE);
            CHECK(glGetError() == GL_NO_ERROR);
        });
    };
    Vkm::OpenGLTest::requireChildContext();
    CHECK(set([] { setCullFace(GL_NONE); }) == REFUSED);
    CHECK(set([] { setFrontFace(GL_NONE); }) == REFUSED);
    CHECK(set([] { setPolygonMode(GL_TRIANGLES); }) == REFUSED);
    CHECK(set([] { setPolygonMode(GL_NONE); }) == REFUSED);
    CHECK(set([] { setClipControl(GL_NONE, GL_ZERO_TO_ONE); }) == REFUSED);
    CHECK(set([] { setClipControl(GL_UPPER_LEFT, GL_NONE); }) == REFUSED);
    CHECK(set([] { setDefaultState(GL_LESS, GL_TRIANGLES); }) == REFUSED);
    CHECK(Vkm::Test::countInLog("faces 0x0 culled") == 1);
    CHECK(Vkm::Test::countInLog("a front face wound 0x0") == 1);
    CHECK(Vkm::Test::countInLog("polygons rasterized as 0x4") == 1);
    CHECK(Vkm::Test::countInLog("polygons rasterized as 0x0") == 1);
    CHECK(Vkm::Test::countInLog("clip space's origin") == 2);
    CHECK(Vkm::Test::countInLog("a default state culling 0x4") == 1);
}

TEST("an attachment at no point, a layer of a 2D texture, draw or read buffers or a blit its header rules out stops the program with the library's asserts on, and with them off it is logged and nothing is set") {
    using Set = std::function<void(FrameBuffer&, const Texture&, const Texture&)>;
    const auto set = [](const Set& refused) {
        return Vkm::Test::inChild([=] {
            Vkm::OpenGLTest::requireDefaultFramebuffer(2, 2);
            {
                const Texture flat("flat", {GL_TEXTURE_2D, GL_RGBA8, 2, 2});
                const Texture layers("layers", {GL_TEXTURE_2D_ARRAY, GL_RGBA8, 2, 2, 2});
                FrameBuffer framebuffer("framebuffer");
                refused(framebuffer, flat, layers);
                GLint attached = -1;
                glGetNamedFramebufferAttachmentParameteriv(
                    framebuffer.id(),
                    GL_COLOR_ATTACHMENT0,
                    GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME,
                    &attached
                );
                CHECK(attached == 0);
                framebuffer.bind();
                CHECK(integerOf(GL_DRAW_BUFFER0) == GL_COLOR_ATTACHMENT0);
                CHECK(integerOf(GL_DRAW_BUFFER1) == GL_NONE);
                CHECK(integerOf(GL_READ_BUFFER) == GL_COLOR_ATTACHMENT0);
            }
            // A texture deleted after an attachment refused lets go of nothing the library remembers.
            CHECK(glGetError() == GL_NO_ERROR);
        });
    };
    Vkm::OpenGLTest::requireChildContext([] { Vkm::OpenGLTest::requireDefaultFramebuffer(2, 2); });
    CHECK(set([](FrameBuffer& framebuffer, const Texture& flat, const Texture&) {
        const auto points = static_cast<GLenum>(integerOf(GL_MAX_COLOR_ATTACHMENTS));
        framebuffer.attach(GL_COLOR_ATTACHMENT0 + points, flat);
    }) == REFUSED);
    CHECK(set([](FrameBuffer& framebuffer, const Texture&, const Texture& layers) {
        framebuffer.attachLayer(GL_DEPTH_COMPONENT, layers, 0, 0);
    }) == REFUSED);
    CHECK(set([](FrameBuffer& framebuffer, const Texture& flat, const Texture&) {
        framebuffer.attach(GL_NONE, flat);
    }) == REFUSED);
    CHECK(set([](FrameBuffer& framebuffer, const Texture& flat, const Texture&) {
        framebuffer.attachLayer(GL_COLOR_ATTACHMENT0, flat, 0, 0);
    }) == REFUSED);
    CHECK(set([](FrameBuffer& framebuffer, const Texture&, const Texture&) {
        framebuffer.setDrawBuffers(nullptr, 2);
    }) == REFUSED);
    CHECK(set([](FrameBuffer&, const Texture&, const Texture&) {
        const GLenum both[2] = {GL_BACK, GL_NONE};
        FrameBuffer().setDrawBuffers(both, 2);
    }) == REFUSED);
    CHECK(set([](FrameBuffer& framebuffer, const Texture&, const Texture&) {
        framebuffer.setDrawBuffer(GL_BACK);
    }) == REFUSED);
    CHECK(set([](FrameBuffer& framebuffer, const Texture&, const Texture&) {
        const GLenum twice[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT0};
        framebuffer.setDrawBuffers(twice, 2);
    }) == REFUSED);
    CHECK(set([](FrameBuffer& framebuffer, const Texture&, const Texture&) {
        framebuffer.setReadBuffer(GL_BACK);
    }) == REFUSED);
    CHECK(set([](FrameBuffer&, const Texture&, const Texture&) {
        FrameBuffer().setReadBuffer(GL_COLOR_ATTACHMENT0);
    }) == REFUSED);
    CHECK(set([](FrameBuffer& framebuffer, const Texture&, const Texture&) {
        FrameBuffer::blit(FrameBuffer(), framebuffer, 0, 0, 2, 2, 0, 0, 2, 2, GL_DEPTH_BUFFER_BIT, GL_LINEAR);
    }) == REFUSED);
    CHECK(set([](FrameBuffer& framebuffer, const Texture&, const Texture&) {
        const GLbitfield stray = GL_COLOR_BUFFER_BIT | 1u;
        FrameBuffer::blit(FrameBuffer(), framebuffer, 0, 0, 2, 2, 0, 0, 2, 2, stray, GL_NEAREST);
    }) == REFUSED);
    CHECK(Vkm::Test::countInLog("is no attachment point of a framebuffer") == 3);
    CHECK(Vkm::Test::countInLog("a layer attached of a 2D texture, which has none") == 1);
    CHECK(Vkm::Test::countInLog("2 draw buffers set from null") == 1);
    CHECK(Vkm::Test::countInLog("2 draw buffers set on the window's framebuffer") == 1);
    CHECK(Vkm::Test::countInLog("none it draws into, or one named before") == 2);
    CHECK(Vkm::Test::countInLog("read from 0x") == 2);
    CHECK(Vkm::Test::countInLog("a blit of mask") == 2);
}

TEST("a framebuffer clears a draw buffer to a float or an unsigned value, and a blit copies its read buffer") {
    Vkm::OpenGLTest::requireContext();
    const Texture floats("floats", {GL_TEXTURE_2D, GL_RGBA8, 2, 2});
    const Texture uints("uints", {GL_TEXTURE_2D, GL_RGBA8UI, 2, 2});
    const Texture copy("copy", {GL_TEXTURE_2D, GL_RGBA8, 2, 2});
    FrameBuffer source("source");
    source.attach(GL_COLOR_ATTACHMENT0, floats);
    source.attach(GL_COLOR_ATTACHMENT1, uints);
    const GLenum both[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    source.setDrawBuffers(both, 2);
    FrameBuffer target("target");
    target.attach(GL_COLOR_ATTACHMENT0, copy);

    source.clearColor(0, glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));
    source.clearColorUnsigned(1, glm::uvec4(7));
    CHECK(texelsOf(floats)[0] == 255);
    CHECK(texelsOf(floats)[1] == 0);
    CHECK(texelsOf(uints, GL_RGBA_INTEGER)[12] == 7);
    FrameBuffer::blit(source, target, 0, 0, 2, 2, 0, 0, 2, 2, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    CHECK(texelsOf(copy) == texelsOf(floats));
}

TEST("a framebuffer with nothing attached is incomplete, and says why") {
    Vkm::OpenGLTest::requireContext();
    const Texture color("color", {GL_TEXTURE_2D, GL_RGBA8, 2, 2});
    const FrameBuffer empty("empty");
    FrameBuffer attached("attached");
    attached.attach(GL_COLOR_ATTACHMENT0, color);
    CHECK(!empty.isComplete());
    CHECK(attached.isComplete());
    CHECK(Vkm::Test::countInLog("incomplete: MISSING_ATTACHMENT") == 1);
}

TEST("a framebuffer's depth clear with depth writes off clears, and leaves them off") {
    Vkm::OpenGLTest::requireContext();
    const Texture depth("depth", {GL_TEXTURE_2D, GL_DEPTH_COMPONENT32F, 2, 2});
    FrameBuffer target("target");
    target.attach(GL_DEPTH_ATTACHMENT, depth);

    setDepthWrite(false);
    target.clearDepth(0.25f);
    float values[4] = {};
    glGetTextureImage(depth.id(), 0, GL_DEPTH_COMPONENT, GL_FLOAT, sizeof(values), values);
    CHECK(values[0] == 0.25f);
    CHECK(integerOf(GL_DEPTH_WRITEMASK) == GL_FALSE);
}
