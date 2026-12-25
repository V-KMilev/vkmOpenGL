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
 * @brief What the library remembers of GL's state, and the driver's limits, asked once.
 *
 * The process has one record, for one context and one thread. docs/how-it-works.md, "What it remembers", lists what is in it. Objects of the kinds remembered here are deleted through deleteName() alone, which takes their names out.
 */
struct State {
    static constexpr uint32_t REMEMBERED_UNITS = 80;  ///< GL guarantees this many. A bind to a unit past them always reaches GL.

    /// The state that core/context.h sets, from GL's initial values.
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
        std::array<bool, 4> colorMask       = {true, true, true, true};  ///< For every draw buffer: red, green, blue, alpha.
        bool                colorMaskSplit  = false;                     ///< One draw buffer's mask was set since colorMask was, so the next set for every buffer reaches GL whatever its values.
        bool                scissorTest     = false;
        GLenum              polygonMode     = GL_FILL;
        bool                alphaToCoverage = false;
        bool                depthClamp      = false;
        bool                offsetFill      = false;
        bool                offsetLine      = false;
        bool                offsetPoint     = false;
        float               offsetFactor    = 0.0f;                      ///< One for every mode, as GL has it.
        float               offsetUnits     = 0.0f;                      ///< One for every mode, in the depth buffer's smallest steps.
    };

    /// A texture a framebuffer holds at one of its attachment points.
    struct Attached {
        GLuint framebuffer = 0;
        GLenum point       = GL_NONE;
        GLuint texture     = 0;
    };

    /// A texture's name, 0 for none, or no value where it is not known.
    using Unit = std::optional<GLuint>;

    /// A texture that an InUseRing copies from, with what a copy from the corner of its level 0 needs.
    struct KeptTexture {
        GLuint   name    = 0;
        GLenum   target  = GL_NONE;
        GLenum   format  = GL_NONE;
        uint32_t samples = 0;  ///< 0 for a texture that is not multisampled.
        uint32_t width   = 0;  ///< The corner's width: one texel, or one block for a format that stores blocks, unless the level is narrower.
        uint32_t height  = 0;  ///< The corner's height, as for the width.
    };

    /// A buffer that an InUseRing copies from.
    struct KeptBuffer {
        GLuint   name  = 0;
        uint32_t bytes = 0;
    };

    uint32_t                           names           = 0;      ///< How many GL names objects, fences and timer rings hold. load() loads no other context unless this is 0.
    Raster                             raster;
    std::array<Unit, REMEMBERED_UNITS> units;                    ///< A unit is not known until its first bind, nor after its texture was deleted, because a texture of another kind may still be bound there.
    GLuint                             array           = 0;
    GLuint                             program         = 0;      ///< The one in use.
    GLuint                             framebuffer     = 0;      ///< Bound for drawing and reading. 0 is the window's.
    GLuint                             indirect        = 0;      ///< The buffer bound for indirect draws.
    uint64_t                           deletedBuffers  = 0;      ///< How many. A vertex array sends a feed from an earlier count again, because the buffer's name may belong to another by then.
    std::vector<Attached>              attached;                 ///< Every texture that a framebuffer holds, so that a deleted one is detached from each.
    float                              maxAnisotropy   = 1.0f;   ///< 1 without an extension that names the limit.
    size_t                             longestLabel    = 0;      ///< In characters, without the terminating zero.
    uint32_t                           colorPoints     = 0;      ///< GL_MAX_COLOR_ATTACHMENTS.
    uint64_t                           timerMask       = 0;      ///< The bits that the GPU's timer has. A shorter counter wraps, so a time is taken modulo it. 0 where it times nothing.
    bool                               parallelCompile = false;  ///< Whether compileInParallel() gave this context's compiles to a thread of the driver's own.
    std::vector<KeptTexture>           keptTextures;             ///< Every living Texture and MultisampleTexture, in the order made.
    std::vector<KeptBuffer>            keptBuffers;              ///< Every living Buffer, in the order made.
    size_t                             nextTexture     = 0;      ///< Where in keptTextures the next turn of an InUseRing falls.
    size_t                             nextBuffer      = 0;      ///< Where in keptBuffers the next turn of an InUseRing falls.
    size_t                             texturesMet     = 0;      ///< How many of keptTextures, from the first, an InUseRing has made its texture to copy into for.
};

/// The record, as load() last started it.
State& state();

/**
 * @brief Start the record anew for the context just loaded: GL's initial values, and the driver's limits.
 *
 * It sets GL to those values too, because the context may have been drawn in before.
 */
void resetState();

/// Turn @p capability on or off in GL, whatever the record says of it.
void setCapability(GLenum capability, bool enable);

/// Bind @p texture, of any target, to sampler unit @p unit, unless it is bound there already.
void bindTextureUnit(uint32_t unit, GLuint texture);

/// Bind vertex array @p array, unless it is bound already.
void bindVertexArray(GLuint array);

/// Use program @p program, unless it is in use already.
void useProgram(GLuint program);

/// Bind @p framebuffer for drawing and reading, unless it is bound already.
void bindFramebuffer(GLuint framebuffer);

/// Bind @p buffer as the draw-indirect buffer, unless it is bound there already.
void bindIndirect(GLuint buffer);

/**
 * @brief Remember that @p framebuffer holds @p texture at @p point, instead of what it held there.
 *
 * @param framebuffer The framebuffer's GL name.
 * @param point       The attachment point. GL_DEPTH_STENCIL_ATTACHMENT counts as two, depth and stencil.
 * @param texture     The texture's GL name, 0 for none.
 */
void rememberAttached(GLuint framebuffer, GLenum point, GLuint texture);

/// Remember a texture just made, for InUseRing, until deleteName() deletes it.
void rememberKept(const State::KeptTexture& texture);

/// Remember a buffer just made, for InUseRing, until deleteName() deletes it.
void rememberKept(const State::KeptBuffer& buffer);

/**
 * @brief Delete a GL object, and take its name out of the record.
 *
 * A texture is first detached from every framebuffer that holds it.
 *
 * @param kind The kind of object.
 * @param name Its GL name. 0 deletes nothing.
 */
void deleteName(Object::Kind kind, GLuint name);

} // namespace Vkm::OpenGL
