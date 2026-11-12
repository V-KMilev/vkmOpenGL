#define VKM_LOG_CATEGORY "CONTEXT"

#include "vkm_opengl/core/context.h"

#include <algorithm>
#include <array>

#include "vkm_log/assert.h"

#include "vkm_opengl/detail/error_handle.h"
#include "vkm_opengl/detail/state.h"

namespace Vkm::OpenGL {

namespace {

struct Answered {
    GLenum name   = GL_NONE;  ///< One that integer() takes.
    size_t values = 0;        ///< How many GL writes for it.
};

constexpr std::array<Answered, 12> ANSWERED = {{
    {GL_MAX_TEXTURE_SIZE, 1},
    {GL_MAX_TEXTURE_IMAGE_UNITS, 1},
    {GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS, 1},
    {GL_MAX_COMPUTE_TEXTURE_IMAGE_UNITS, 1},
    {GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS, 1},
    {GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS, 1},
    {GL_MAX_FRAGMENT_SHADER_STORAGE_BLOCKS, 1},
    {GL_MAX_COMPUTE_SHADER_STORAGE_BLOCKS, 1},
    {GL_MAX_COMBINED_SHADER_STORAGE_BLOCKS, 1},
    {GL_MAX_COLOR_TEXTURE_SAMPLES, 1},
    {GL_MAX_DEPTH_TEXTURE_SAMPLES, 1},
    {GL_VIEWPORT, 4},
}};

constexpr size_t mostValues() {
    size_t most = 0;
    for (const Answered& answered : ANSWERED) most = std::max(most, answered.values);
    return most;
}

void toggle(bool& cached, GLenum capability, bool enable) {
    if (cached == enable) return;
    cached = enable;
    if (enable) VKM_OPENGL_CHECK(glEnable(capability));
    else        VKM_OPENGL_CHECK(glDisable(capability));
}

State::Raster& raster() {
    return state().raster;
}

bool culls(GLenum face) {
    return face == GL_BACK || face == GL_FRONT || face == GL_FRONT_AND_BACK;
}

bool rasterizes(GLenum mode) {
    return mode == GL_FILL || mode == GL_LINE || mode == GL_POINT;
}

} // namespace

void setViewport(int32_t x, int32_t y, uint32_t width, uint32_t height) {
    VKM_OPENGL_CHECK(glViewport(x, y, static_cast<GLsizei>(width), static_cast<GLsizei>(height)));
}

void setScissorTest(bool enable) {
    toggle(raster().scissorTest, GL_SCISSOR_TEST, enable);
}

void setScissor(int32_t x, int32_t y, uint32_t width, uint32_t height) {
    VKM_OPENGL_CHECK(glScissor(x, y, static_cast<GLsizei>(width), static_cast<GLsizei>(height)));
}

void setDepthTest(bool enable) {
    toggle(raster().depthTest, GL_DEPTH_TEST, enable);
}

void setDepthFunc(GLenum func) {
    if (raster().depthFunc == func) return;
    raster().depthFunc = func;
    VKM_OPENGL_CHECK(glDepthFunc(func));
}

void setDepthWrite(bool enable) {
    if (raster().depthWrite == enable) return;
    raster().depthWrite = enable;
    VKM_OPENGL_CHECK(glDepthMask(enable ? GL_TRUE : GL_FALSE));
}

void setFaceCulling(bool enable) {
    toggle(raster().faceCulling, GL_CULL_FACE, enable);
}

void setCullFace(GLenum face) {
    const bool held = VKM_GUARD(
        culls(face),
        "faces 0x%x culled, not GL_BACK, GL_FRONT or GL_FRONT_AND_BACK",
        face
    );
    if (!held) return;
    if (raster().cullFace == face) return;
    raster().cullFace = face;
    VKM_OPENGL_CHECK(glCullFace(face));
}

void setFrontFace(GLenum winding) {
    const bool wound = winding == GL_CCW || winding == GL_CW;
    if (!VKM_GUARD(wound, "a front face wound 0x%x, not GL_CCW or GL_CW", winding)) return;
    if (raster().frontFace == winding) return;
    raster().frontFace = winding;
    VKM_OPENGL_CHECK(glFrontFace(winding));
}

void setBlending(bool enable) {
    toggle(raster().blending, GL_BLEND, enable);
}

void setBlendFunc(GLenum src, GLenum dst) {
    if (raster().blendSrc == src && raster().blendDst == dst) return;
    raster().blendSrc = src;
    raster().blendDst = dst;
    VKM_OPENGL_CHECK(glBlendFunc(src, dst));
}

void setColorMask(bool r, bool g, bool b, bool a) {
    const std::array<bool, 4> mask = {r, g, b, a};
    if (!raster().colorMaskSplit && raster().colorMask == mask) return;
    raster().colorMask      = mask;
    raster().colorMaskSplit = false;
    VKM_OPENGL_CHECK(glColorMask(r, g, b, a));
}

void setColorMask(uint32_t drawBuffer, bool r, bool g, bool b, bool a) {
    raster().colorMaskSplit = true;
    VKM_OPENGL_CHECK(glColorMaski(drawBuffer, r, g, b, a));
}

void setAlphaToCoverage(bool enable) {
    toggle(raster().alphaToCoverage, GL_SAMPLE_ALPHA_TO_COVERAGE, enable);
}

void setPolygonOffset(GLenum mode, bool enable, float factor, float units) {
    const bool held = VKM_GUARD(
        rasterizes(mode),
        "a polygon offset is for GL_FILL, GL_LINE or GL_POINT, not 0x%x",
        mode
    );
    if (!held) return;
    if (enable && (raster().offsetFactor != factor || raster().offsetUnits != units)) {
        raster().offsetFactor = factor;
        raster().offsetUnits  = units;
        VKM_OPENGL_CHECK(glPolygonOffset(factor, units));
    }
    switch (mode) {
        case GL_FILL:  toggle(raster().offsetFill, GL_POLYGON_OFFSET_FILL, enable);   break;
        case GL_LINE:  toggle(raster().offsetLine, GL_POLYGON_OFFSET_LINE, enable);   break;
        case GL_POINT: toggle(raster().offsetPoint, GL_POLYGON_OFFSET_POINT, enable); break;
        default:       break;
    }
}

void setDepthClamp(bool enable) {
    toggle(raster().depthClamp, GL_DEPTH_CLAMP, enable);
}

void setClipControl(GLenum origin, GLenum depth) {
    const bool held = VKM_GUARD(
        (origin == GL_LOWER_LEFT || origin == GL_UPPER_LEFT)
            && (depth == GL_NEGATIVE_ONE_TO_ONE || depth == GL_ZERO_TO_ONE),
        "clip space's origin 0x%x and depth 0x%x",
        origin,
        depth
    );
    if (!held) return;
    VKM_OPENGL_CHECK(glClipControl(origin, depth));
}

void setSeamlessCubes(bool enable) {
    if (enable) VKM_OPENGL_CHECK(glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS));
    else        VKM_OPENGL_CHECK(glDisable(GL_TEXTURE_CUBE_MAP_SEAMLESS));
}

void setPolygonMode(GLenum mode) {
    const bool held = VKM_GUARD(
        rasterizes(mode),
        "polygons rasterized as 0x%x, not GL_FILL, GL_LINE or GL_POINT",
        mode
    );
    if (!held) return;
    if (raster().polygonMode == mode) return;
    raster().polygonMode = mode;
    VKM_OPENGL_CHECK(glPolygonMode(GL_FRONT_AND_BACK, mode));
}

GLenum frontFace() {
    return raster().frontFace;
}

void setDefaultState(GLenum depthFunc, GLenum cullFace) {
    const bool held = VKM_GUARD(
        cullFace == GL_NONE || culls(cullFace),
        "a default state culling 0x%x, not GL_BACK, GL_FRONT, GL_FRONT_AND_BACK or GL_NONE",
        cullFace
    );
    if (!held) return;
    setDepthTest(true);
    setDepthFunc(depthFunc);
    setDepthWrite(true);

    setFaceCulling(cullFace != GL_NONE);
    setCullFace(cullFace != GL_NONE ? cullFace : GL_BACK);
    setFrontFace(GL_CCW);

    setBlending(false);
    setBlendFunc(GL_ONE, GL_ZERO);

    setColorMask(true, true, true, true);
    setScissorTest(false);

    setPolygonMode(GL_FILL);

    setAlphaToCoverage(false);
    setPolygonOffset(GL_FILL, false);
    setPolygonOffset(GL_LINE, false);
    setPolygonOffset(GL_POINT, false);
    setDepthClamp(false);
}

int32_t integer(GLenum name) {
    const auto taken = [name](const Answered& answered) { return answered.name == name; };
    const bool held = std::any_of(ANSWERED.begin(), ANSWERED.end(), taken);
    if (!VKM_GUARD(held, "integer(0x%x) asks for a name it does not take", name)) return 0;
    std::array<GLint, mostValues()> values = {};
    VKM_OPENGL_CHECK(glGetIntegerv(name, values.data()));
    return values[0];
}

std::string versionString() {
    const GLubyte* version = nullptr;
    VKM_OPENGL_CHECK(version = glGetString(GL_VERSION));
    return version ? reinterpret_cast<const char*>(version) : std::string();
}

std::string rendererString() {
    const GLubyte* renderer = nullptr;
    VKM_OPENGL_CHECK(renderer = glGetString(GL_RENDERER));
    return renderer ? reinterpret_cast<const char*>(renderer) : std::string();
}

void memoryBarrier(GLbitfield barriers) {
    VKM_OPENGL_CHECK(glMemoryBarrier(barriers));
}

} // namespace Vkm::OpenGL
