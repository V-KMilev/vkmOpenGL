#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/object.h"

namespace Vkm::OpenGL {

/**
 * @brief What the library remembers GL holds, so a set or a bind that changes nothing goes no further (docs/how-it-works.md, "What it remembers"), and the driver's limits, asked once.
 *
 * One record a process, as the library runs on one context from one thread. load() starts it anew for the context it loads. Every name of a kind remembered here is deleted through deleteName(), which forgets it wherever it is remembered.
 */
struct State {
    static constexpr uint32_t REMEMBERED_UNITS = 80;  ///< GL guarantees 80 sampler units; one past them is bound every time.

    /// The raster state core/context.h sets, from GL's initial values.
    struct Raster {
        bool                depthTest       = false;
        GLenum              depthFunc       = GL_LESS;
        bool                depthWrite      = true;
        bool                faceCulling     = false;
        GLenum              cullFace        = GL_BACK;
        GLenum              frontFace       = GL_CCW;
        bool                blending        = false;
        GLenum              blendSrc        = GL_ONE;
        GLenum              blendDst        = GL_ZERO;
        std::array<bool, 4> colorMask       = {true, true, true, true};  ///< The RGBA setColorMask() for every draw buffer last set.
        bool                colorMaskSplit  = false;                     ///< Whether a draw buffer's mask was set alone since colorMask: the next set for every buffer then reaches GL, whatever it is given.
        bool                scissorTest     = false;
        GLenum              polygonMode     = GL_FILL;
        bool                alphaToCoverage = false;
        bool                depthClamp      = false;
        bool                offsetFill      = false;                     ///< Whether the depth of polygons rasterized as GL_FILL is offset.
        bool                offsetLine      = false;                     ///< Whether the depth of polygons rasterized as GL_LINE is offset.
        bool                offsetPoint     = false;                     ///< Whether the depth of polygons rasterized as GL_POINT is offset.
        float               offsetFactor    = 0.0f;                      ///< The slope's multiplier last applied, one for every mode.
        float               offsetUnits     = 0.0f;                      ///< The constant last applied, in the depth buffer's smallest steps, one for every mode.
    };

    /// A texture a framebuffer holds at one of its attachment points.
    struct Attached {
        GLuint framebuffer = 0;
        GLenum point       = GL_NONE;
        GLuint texture     = 0;
    };

    /// What a sampler unit holds, a texture or 0 for none, if known.
    using Unit = std::optional<GLuint>;

    uint32_t                           names           = 0;      ///< The names objects and fences hold: load() loads no other context while one is held.
    Raster                             raster;
    std::array<Unit, REMEMBERED_UNITS> units;                    ///< What each sampler unit holds: unknown once the texture it held is deleted, as another kind's may still be bound there.
    GLuint                             array           = 0;      ///< The vertex array bound.
    GLuint                             program         = 0;      ///< The program in use.
    GLuint                             framebuffer     = 0;      ///< The framebuffer bound for drawing and reading: 0 the window's.
    GLuint                             indirect        = 0;      ///< The draw-indirect buffer.
    uint64_t                           deletedBuffers  = 0;      ///< Buffers deleteName() deleted: a vertex array's feed remembered at another count is made again.
    std::vector<Attached>              attached;                 ///< Every texture a framebuffer holds, so a deleted one is let go of by each, not by the bound one alone.
    float                              maxAnisotropy   = 1.0f;   ///< GL_MAX_TEXTURE_MAX_ANISOTROPY, or 1 without the extension that names it.
    size_t                             longestLabel    = 0;      ///< The most characters of a label the driver takes: GL refuses one of GL_MAX_LABEL_LENGTH or more.
    uint32_t                           colorPoints     = 0;      ///< GL_MAX_COLOR_ATTACHMENTS: a framebuffer's color points are GL_COLOR_ATTACHMENT0 and those after it, below it.
    bool                               parallelCompile = false;  ///< Whether ShaderBase::compileInParallel() handed this context's compiles to a thread of the driver's own.
};

/// The record, as load() last started it.
State& state();

/// Start the record anew, for the context load() has just loaded: GL's initial values, and the limits asked of its driver.
void resetState();

/// Bind @p texture, of any target, to sampler unit @p unit, unless it is bound there already.
void bindTextureUnit(uint32_t unit, GLuint texture);

/// Bind vertex array @p array, unless it is bound already.
void bindVertexArray(GLuint array);

/// Use program @p program, unless it is in use already.
void useProgram(GLuint program);

/// Bind @p framebuffer for drawing and reading both, unless it is bound already.
void bindFramebuffer(GLuint framebuffer);

/// Bind @p buffer as the draw-indirect buffer, unless it is bound there already.
void bindIndirect(GLuint buffer);

/**
 * @brief Remember that @p framebuffer holds @p texture at @p point, in place of what it held there.
 *
 * @param framebuffer The framebuffer's GL name.
 * @param point       The attachment point, e.g. GL_COLOR_ATTACHMENT0; GL_DEPTH_STENCIL_ATTACHMENT is remembered as the depth point and the stencil point.
 * @param texture     The texture; 0 holds none.
 */
void rememberAttached(GLuint framebuffer, GLenum point, GLuint texture);

/**
 * @brief Delete @p name, and forget it wherever it is remembered: bound, or attached to a framebuffer, which then lets it go.
 *
 * @param kind What it names.
 * @param name The name; 0 deletes nothing.
 */
void deleteName(Object::Kind kind, GLuint name);

} // namespace Vkm::OpenGL
