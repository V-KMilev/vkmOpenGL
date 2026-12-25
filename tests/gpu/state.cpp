// What the setters of the drawing state, and a framebuffer's clears and blits, change in GL.

#include <EGL/egl.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string>

#include <glm/glm.hpp>

#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/core/context.h"
#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/load.h"
#include "vkm_opengl/shader/shader.h"
#include "vkm_opengl/target/frame_buffer.h"
#include "vkm_opengl/texture/multisample_texture.h"
#include "vkm_opengl/texture/texture.h"
#include "vkm_opengl/vertex/vertex_array.h"

#include "gpu/context.h"
#include "refused.h"
#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

using namespace Vkm::OpenGL;
using Vkm::OpenGLTest::REFUSED;

namespace {

GLint integerOf(GLenum name) {
    GLint value = -1;  // Stays so for a name that GL does not take.
    glGetIntegerv(name, &value);
    return value;
}

GLfloat floatOf(GLenum name) {
    GLfloat value = 0.0f;
    glGetFloatv(name, &value);
    return value;
}

std::array<GLint, 4> rectangleOf(GLenum name) {
    std::array<GLint, 4> rectangle = {};
    glGetIntegerv(name, rectangle.data());
    return rectangle;
}

GLint polygonMode() {
    // Two equal values, for the front and for the back.
    GLint modes[2] = {};
    glGetIntegerv(GL_POLYGON_MODE, modes);
    return modes[0];
}

std::string pointFolder(const std::string& name) {
    const auto folder = Vkm::Test::scratch() / name;
    Vkm::Test::writeText(folder / "vertex.shader", "void main() { gl_Position = vec4(vec3(0.0), 1.0); }\n");
    Vkm::Test::writeText(folder / "fragment.shader", "out vec4 color;\nvoid main() { color = vec4(1.0); }\n");
    return folder.string();
}

std::array<uint8_t, 16> texelsOf(const Texture& texture, GLenum format = GL_RGBA) {
    std::array<uint8_t, 16> texels = {};
    glGetTextureImage(texture.id(), 0, format, GL_UNSIGNED_BYTE, sizeof(texels), texels.data());
    return texels;
}

GLint g_usedInClear = -1;  ///< The program that GL had in use when the driver was last asked to clear.

PFNGLCLEARNAMEDFRAMEBUFFERFVPROC  g_clearFloats    = nullptr;  ///< The driver's, which the watchers below call on.
PFNGLCLEARNAMEDFRAMEBUFFERUIVPROC g_clearUnsigneds = nullptr;

void GLAD_API_PTR clearingFloats(GLuint framebuffer, GLenum buffer, GLint drawBuffer, const GLfloat* value) {
    g_usedInClear = integerOf(GL_CURRENT_PROGRAM);
    g_clearFloats(framebuffer, buffer, drawBuffer, value);
}

void GLAD_API_PTR clearingUnsigneds(GLuint framebuffer, GLenum buffer, GLint drawBuffer, const GLuint* value) {
    g_usedInClear = integerOf(GL_CURRENT_PROGRAM);
    g_clearUnsigneds(framebuffer, buffer, drawBuffer, value);
}

} // namespace

TEST("the window's framebuffer binds, clears and takes a blit like any other") {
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
}

TEST("setDefaultState() sets the depth comparison and the culled faces that it is given") {
    Vkm::OpenGLTest::requireContext();
    setFaceCulling(true);
    setCullFace(GL_FRONT);

    setDefaultState(GL_GEQUAL, GL_NONE);
    CHECK(glIsEnabled(GL_DEPTH_TEST) == GL_TRUE);
    CHECK(integerOf(GL_DEPTH_FUNC) == GL_GEQUAL);
    CHECK(glIsEnabled(GL_CULL_FACE) == GL_FALSE);
    CHECK(integerOf(GL_CULL_FACE_MODE) == GL_BACK);

    setDefaultState(GL_LESS, GL_FRONT);
    CHECK(integerOf(GL_DEPTH_FUNC) == GL_LESS);
    CHECK(glIsEnabled(GL_CULL_FACE) == GL_TRUE);
    CHECK(integerOf(GL_CULL_FACE_MODE) == GL_FRONT);
}

TEST("setDefaultState() undoes what a pass set for itself, except the viewport and the scissor rectangle") {
    Vkm::OpenGLTest::requireContext();
    setViewport(1, 2, 3, 4);
    setScissor(5, 6, 7, 8);
    setScissorTest(true);
    setBlending(true);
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
    CHECK(glIsEnabled(GL_BLEND) == GL_FALSE);
    CHECK(glIsEnabled(GL_SCISSOR_TEST) == GL_FALSE);
    CHECK(rectangleOf(GL_VIEWPORT) == std::array<GLint, 4>{1, 2, 3, 4});
    CHECK(rectangleOf(GL_SCISSOR_BOX) == std::array<GLint, 4>{5, 6, 7, 8});
}

TEST("each setter of the rasterizing state reaches OpenGL") {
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
    CHECK(rectangleOf(GL_VIEWPORT) == std::array<GLint, 4>{1, 2, 3, 4});
    setScissor(5, 6, 7, 8);
    CHECK(rectangleOf(GL_SCISSOR_BOX) == std::array<GLint, 4>{5, 6, 7, 8});
}

TEST("setting the color mask of every draw buffer undoes a mask set for one of them") {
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

TEST("setting a state to the value it already has makes no OpenGL call") {
    Vkm::OpenGLTest::requireContext();
    setBlending(true);
    setDepthFunc(GL_GEQUAL);

    // Set without the library's knowledge, so its own repeated sets make no GL call.
    glDisable(GL_BLEND);
    glDepthFunc(GL_LESS);
    setBlending(true);
    setDepthFunc(GL_GEQUAL);
    CHECK(glIsEnabled(GL_BLEND) == GL_FALSE);
    CHECK(integerOf(GL_DEPTH_FUNC) == GL_LESS);
}

TEST("a state of several values is set again when only one of them changed") {
    Vkm::OpenGLTest::requireContext();
    setBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    setBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    CHECK(integerOf(GL_BLEND_SRC_RGB) == GL_ONE);
    setBlendFunc(GL_ONE, GL_ONE);
    CHECK(integerOf(GL_BLEND_DST_RGB) == GL_ONE);

    // Each set turns off one more channel, which is all that changes.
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

TEST("a framebuffer clears a draw buffer to a color, and a blit copies its pixels") {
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

TEST("each clear runs with no program in use, and leaves in use the one that was") {
    Vkm::OpenGLTest::requireContext();
    constexpr int SIDE = 4;
    const Shader point(pointFolder("point"));
    const Texture colors("colors", {GL_TEXTURE_2D, GL_RGBA8, SIDE, SIDE});
    const Texture ids("ids", {GL_TEXTURE_2D, GL_RGBA32UI, SIDE, SIDE});
    const Texture depth("depth", {GL_TEXTURE_2D, GL_DEPTH_COMPONENT32F, SIDE, SIDE});
    FrameBuffer floats("floats");
    floats.attach(GL_COLOR_ATTACHMENT0, colors);
    floats.attach(GL_DEPTH_ATTACHMENT, depth);
    FrameBuffer unsigneds("unsigneds");
    unsigneds.attach(GL_COLOR_ATTACHMENT0, ids);
    g_clearFloats                   = glad_glClearNamedFramebufferfv;
    g_clearUnsigneds                = glad_glClearNamedFramebufferuiv;
    glad_glClearNamedFramebufferfv  = clearingFloats;
    glad_glClearNamedFramebufferuiv = clearingUnsigneds;

    point.bind();
    const std::function<void()> clears[] = {
        [&] { floats.clearColor(0, glm::vec4(0.0f)); },
        [&] { unsigneds.clearColorUnsigned(0, glm::uvec4(0)); },
        [&] { floats.clearDepth(1.0f); },
    };
    for (const std::function<void()>& clear : clears) {
        g_usedInClear = -1;
        clear();
        CHECK(g_usedInClear == 0);
        CHECK(integerOf(GL_CURRENT_PROGRAM) == static_cast<GLint>(point.id()));
    }
}

TEST("a program bound once draws after a clear") {
    // A window of one pixel, whose center the point covers.
    Vkm::OpenGLTest::requireDefaultFramebuffer(1, 1);
    const Shader point(pointFolder("point"));
    const VertexArray none("none");
    FrameBuffer window;
    window.bind();
    setViewport(0, 0, 1, 1);
    point.bind();
    window.clearColor(0, glm::vec4(0.0f, 0.0f, 0.0f, 1.0f));
    none.drawArrays(GL_POINTS, 0, 1);
    uint8_t rgba[4] = {};
    glReadnPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, sizeof(rgba), rgba);
    CHECK(rgba[0] == 255);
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

TEST("clearing the depth works while depth writes are off and leaves them off") {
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
