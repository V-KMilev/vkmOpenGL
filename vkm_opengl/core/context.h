#pragma once

#include <cstdint>
#include <string>

#include "vkm_opengl/core/gl.h"

namespace Vkm::OpenGL {

// The pipeline state a renderer sets, through what the library remembers GL holds, so a set that changes nothing goes no further. One record holds it (docs/how-it-works.md, "What it remembers"), which load() starts at GL's own initial values; the viewport, the scissor rectangle and the state set once pass straight through.

/**
 * @brief Set the viewport.
 *
 * @param x      Its left, in pixels from the framebuffer's lower left.
 * @param y      Its bottom, likewise.
 * @param width  In pixels.
 * @param height In pixels.
 */
void setViewport(int32_t x, int32_t y, uint32_t width, uint32_t height);

/**
 * @brief Turn the scissor test on or off.
 *
 * @param enable True: what falls outside setScissor()'s rectangle is not drawn.
 */
void setScissorTest(bool enable);

/**
 * @brief Set the scissor rectangle.
 *
 * @param x      Its left, in pixels from the framebuffer's lower left.
 * @param y      Its bottom, likewise.
 * @param width  In pixels.
 * @param height In pixels.
 */
void setScissor(int32_t x, int32_t y, uint32_t width, uint32_t height);

/**
 * @brief Turn the depth test on or off.
 *
 * @param enable True: a fragment is drawn only where setDepthFunc()'s comparison passes.
 */
void setDepthTest(bool enable);

/**
 * @brief Set the depth test's comparison.
 *
 * @param func The fragment's depth against the buffer's, e.g. GL_LESS, or GL_GEQUAL for reversed depth.
 */
void setDepthFunc(GLenum func);

/**
 * @brief Turn writes to the depth buffer on or off.
 *
 * @param enable True: a fragment drawn writes its depth.
 */
void setDepthWrite(bool enable);

/**
 * @brief Turn face culling on or off.
 *
 * @param enable True: the faces setCullFace() names are not drawn.
 */
void setFaceCulling(bool enable);

/**
 * @brief Set which faces culling drops.
 *
 * @param face GL_BACK, GL_FRONT or GL_FRONT_AND_BACK.
 */
void setCullFace(GLenum face);

/**
 * @brief Set which winding faces front.
 *
 * @param winding GL_CCW or GL_CW, as seen on screen.
 */
void setFrontFace(GLenum winding);

/**
 * @brief The winding that faces front.
 *
 * @return GL_CCW or GL_CW, as last set.
 */
GLenum frontFace();

/**
 * @brief Turn blending on or off.
 *
 * @param enable True: a fragment blends with what is drawn by setBlendFunc()'s factors.
 */
void setBlending(bool enable);

/**
 * @brief The blend factors.
 *
 * @param src What the fragment is multiplied by, e.g. GL_SRC_ALPHA.
 * @param dst What the framebuffer's value is multiplied by, e.g. GL_ONE_MINUS_SRC_ALPHA.
 */
void setBlendFunc(GLenum src, GLenum dst);

/**
 * @brief Which channels every color draw buffer takes writes to.
 *
 * @param r Whether red is written.
 * @param g Whether green is written.
 * @param b Whether blue is written.
 * @param a Whether alpha is written.
 */
void setColorMask(bool r, bool g, bool b, bool a);

/**
 * @brief Which channels one color draw buffer alone takes writes to.
 *
 * The next setColorMask() for every buffer then applies whatever it is given, as the buffers no longer agree with what it last set.
 *
 * @param drawBuffer The draw buffer's index, as setDrawBuffers() counts them: one mask an index, whatever framebuffer is bound.
 * @param r          Whether red is written.
 * @param g          Whether green is written.
 * @param b          Whether blue is written.
 * @param a          Whether alpha is written.
 */
void setColorMask(uint32_t drawBuffer, bool r, bool g, bool b, bool a);

/**
 * @brief Read a fragment's alpha as the share of its samples it covers.
 *
 * Under multisampling a cutout's edge then blends rather than steps.
 *
 * @param enable True to read it so.
 */
void setAlphaToCoverage(bool enable);

/**
 * @brief Offset the depth of polygons rasterized as @p mode.
 *
 * Each fragment's depth moves by factor * its slope + units * the depth's resolution. One offset holds for every mode; @p enable turns it on or off for @p mode alone.
 *
 * @param mode   GL_FILL, GL_LINE or GL_POINT.
 * @param enable True to offset that mode's polygons.
 * @param factor The slope's multiplier.
 * @param units  The constant, in the depth buffer's smallest steps.
 */
void setPolygonOffset(GLenum mode, bool enable, float factor = 0.0f, float units = 0.0f);

/**
 * @brief Clamp depth to the depth range, rather than clip what lies past the near and far planes.
 *
 * @param enable True to clamp, false to clip.
 */
void setDepthClamp(bool enable);

/**
 * @brief Where clip space's origin and depth range lie (glClipControl).
 *
 * Uncached: set once, as the depth convention the whole application keeps.
 *
 * @param origin GL_LOWER_LEFT or GL_UPPER_LEFT.
 * @param depth  GL_NEGATIVE_ONE_TO_ONE or GL_ZERO_TO_ONE.
 */
void setClipControl(GLenum origin, GLenum depth);

/**
 * @brief Filter a cube map across its faces' seams; uncached, set once.
 *
 * @param enable True to filter across them.
 */
void setSeamlessCubes(bool enable);

/**
 * @brief Set how polygons rasterize, front and back alike: the core profile has one mode for both.
 *
 * @param mode GL_FILL, GL_LINE or GL_POINT.
 */
void setPolygonMode(GLenum mode);

/**
 * @brief Set every cached piece of state to where a renderer's passes start.
 *
 * The depth test on with @p depthFunc, and depth written; @p cullFace culled, the front counter-clockwise; no blending (factors GL_ONE and GL_ZERO); every color channel written; no scissor test; polygons filled, with no offset; no alpha to coverage; depth clipped, not clamped. The viewport and the scissor rectangle are left as they are.
 *
 * @param depthFunc The depth test's comparison: the renderer's depth convention.
 * @param cullFace  The faces culled, GL_BACK, GL_FRONT or GL_FRONT_AND_BACK; GL_NONE culls none, and leaves GL_BACK as the faces a later setFaceCulling(true) culls.
 */
void setDefaultState(GLenum depthFunc, GLenum cullFace);

/**
 * @brief One of the driver's limits a host checks once, as it starts, or the viewport (glGetIntegerv), uncached.
 *
 * It takes only the names listed: GL answers some with a list as long as the driver makes it, which no buffer of a fixed size holds, and a driver may add more.
 *
 * @param name GL_MAX_TEXTURE_SIZE, GL_MAX_TEXTURE_IMAGE_UNITS, GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS, GL_MAX_COMPUTE_TEXTURE_IMAGE_UNITS, GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS, GL_MAX_COLOR_TEXTURE_SAMPLES, GL_MAX_DEPTH_TEXTURE_SAMPLES or GL_VIEWPORT; any other, with the library's asserts off, answers 0, the driver not asked.
 * @return Its value; GL_VIEWPORT's first, its x.
 */
int32_t integer(GLenum name);

/// GL_VERSION, e.g. "4.6.0 ...": empty when unavailable.
std::string versionString();

/// GL_RENDERER, the device: empty when unavailable.
std::string rendererString();

/**
 * @brief Order what earlier commands wrote before what later ones read (glMemoryBarrier).
 *
 * @param barriers How the later commands read it: e.g. GL_SHADER_STORAGE_BARRIER_BIT, or several OR-ed.
 */
void memoryBarrier(GLbitfield barriers);

} // namespace Vkm::OpenGL
