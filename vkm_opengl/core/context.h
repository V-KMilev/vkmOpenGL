#pragma once

#include <cstdint>
#include <string>

#include "vkm_opengl/core/gl.h"

namespace Vkm::OpenGL {

// docs/how-it-works.md, "What it remembers", lists which of these skip a value that is already set.

/**
 * @brief Set the viewport.
 *
 * @param x      Left edge, in pixels from the framebuffer's lower left corner.
 * @param y      Bottom edge, from the same corner.
 * @param width  In pixels.
 * @param height In pixels.
 */
void setViewport(int32_t x, int32_t y, uint32_t width, uint32_t height);

/**
 * @brief Turn the scissor test on or off.
 *
 * @param enable True draws nothing outside setScissor()'s rectangle.
 */
void setScissorTest(bool enable);

/**
 * @brief Set the scissor rectangle.
 *
 * @param x      Left edge, in pixels from the framebuffer's lower left corner.
 * @param y      Bottom edge, from the same corner.
 * @param width  In pixels.
 * @param height In pixels.
 */
void setScissor(int32_t x, int32_t y, uint32_t width, uint32_t height);

/**
 * @brief Turn the depth test on or off.
 *
 * @param enable True draws a fragment only where setDepthFunc()'s comparison passes.
 */
void setDepthTest(bool enable);

/**
 * @brief Set the depth test's comparison.
 *
 * @param func E.g. GL_LESS, or GL_GEQUAL for reversed depth.
 */
void setDepthFunc(GLenum func);

/**
 * @brief Turn writes to the depth buffer on or off.
 *
 * @param enable True writes depth, but only while the depth test is on.
 */
void setDepthWrite(bool enable);

/**
 * @brief Turn face culling on or off.
 *
 * @param enable True skips the faces setCullFace() names.
 */
void setFaceCulling(bool enable);

/**
 * @brief Set which faces are culled.
 *
 * @param face GL_BACK, GL_FRONT or GL_FRONT_AND_BACK.
 */
void setCullFace(GLenum face);

/**
 * @brief Set which winding makes a face the front one.
 *
 * @param winding GL_CCW or GL_CW, as seen on screen.
 */
void setFrontFace(GLenum winding);

/**
 * @brief The winding that makes a face the front one.
 *
 * @return GL_CCW or GL_CW, as last set.
 */
GLenum frontFace();

/**
 * @brief Turn blending on or off.
 *
 * @param enable True blends by setBlendFunc()'s factors.
 */
void setBlending(bool enable);

/**
 * @brief Set the blend factors.
 *
 * @param src Multiplies the fragment, e.g. GL_SRC_ALPHA.
 * @param dst Multiplies what the framebuffer holds, e.g. GL_ONE_MINUS_SRC_ALPHA.
 */
void setBlendFunc(GLenum src, GLenum dst);

/**
 * @brief Set which channels every color draw buffer is written in.
 *
 * @param r Whether red is written.
 * @param g Whether green is written.
 * @param b Whether blue is written.
 * @param a Whether alpha is written.
 */
void setColorMask(bool r, bool g, bool b, bool a);

/**
 * @brief Set which channels one color draw buffer is written in.
 *
 * @param drawBuffer Its index, as setDrawBuffers() counts them. GL keeps the mask for the index, whatever framebuffer is bound.
 * @param r          Whether red is written.
 * @param g          Whether green is written.
 * @param b          Whether blue is written.
 * @param a          Whether alpha is written.
 */
void setColorMask(uint32_t drawBuffer, bool r, bool g, bool b, bool a);

/**
 * @brief Let a fragment's alpha decide how many of its samples it covers.
 *
 * @param enable Has an effect only with multisampling.
 */
void setAlphaToCoverage(bool enable);

/**
 * @brief Offset the depth of polygons drawn as @p mode, by factor * slope + units * the depth buffer's smallest step.
 *
 * @param mode   GL_FILL, GL_LINE or GL_POINT.
 * @param enable For @p mode alone. False leaves the factor and the units as they are.
 * @param factor Shared by the three modes.
 * @param units  Shared by the three modes.
 */
void setPolygonOffset(GLenum mode, bool enable, float factor = 0.0f, float units = 0.0f);

/**
 * @brief Choose what happens to geometry past the near and far planes.
 *
 * @param enable True clamps its depth, false clips it.
 */
void setDepthClamp(bool enable);

/**
 * @brief Set where clip space has its origin and its depth range (glClipControl).
 *
 * @param origin GL_LOWER_LEFT or GL_UPPER_LEFT.
 * @param depth  GL_NEGATIVE_ONE_TO_ONE or GL_ZERO_TO_ONE.
 */
void setClipControl(GLenum origin, GLenum depth);

/**
 * @brief Filter cube maps across the seams between their faces.
 *
 * @param enable True filters across the seams.
 */
void setSeamlessCubes(bool enable);

/**
 * @brief Set how polygons are drawn, front and back faces alike.
 *
 * @param mode GL_FILL, GL_LINE or GL_POINT.
 */
void setPolygonMode(GLenum mode);

/**
 * @brief Set the remembered drawing state to what a renderer's passes start from.
 *
 * The depth test is on and depth is written. Counter-clockwise faces are the front ones. Blending, with factors GL_ONE and GL_ZERO, the scissor test, polygon offsets, alpha to coverage and depth clamping are off. Every color channel is written, and polygons are filled. The viewport and the scissor rectangle stay as they are.
 *
 * @param depthFunc The depth test's comparison.
 * @param cullFace  GL_BACK, GL_FRONT or GL_FRONT_AND_BACK. GL_NONE culls none, and a later setFaceCulling(true) then culls GL_BACK.
 */
void setDefaultState(GLenum depthFunc, GLenum cullFace);

/**
 * @brief Ask the driver for one of its limits (glGetIntegerv).
 *
 * @param name GL_MAX_TEXTURE_SIZE, GL_MAX_TEXTURE_IMAGE_UNITS, GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS, GL_MAX_COMPUTE_TEXTURE_IMAGE_UNITS, GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS, GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS, GL_MAX_FRAGMENT_SHADER_STORAGE_BLOCKS, GL_MAX_COMPUTE_SHADER_STORAGE_BLOCKS, GL_MAX_COMBINED_SHADER_STORAGE_BLOCKS, GL_MAX_COLOR_TEXTURE_SAMPLES or GL_MAX_DEPTH_TEXTURE_SAMPLES.
 * @return The value. With the library's asserts off, 0 for any other name.
 */
int32_t integer(GLenum name);

/**
 * @brief The driver's GL_VERSION, e.g. "4.6.0 ...".
 *
 * Empty when it is not available.
 */
std::string versionString();

/**
 * @brief The driver's GL_RENDERER, which names the device.
 *
 * Empty when it is not available.
 */
std::string rendererString();

/**
 * @brief Make what earlier shaders wrote to images and buffers visible to later commands (glMemoryBarrier).
 *
 * @param barriers How the later commands read it, e.g. GL_SHADER_STORAGE_BARRIER_BIT. Several may be OR-ed.
 */
void memoryBarrier(GLbitfield barriers);

/**
 * @brief Send the commands issued so far to the GPU, and wait for none of them (glFlush).
 *
 * A driver may keep commands back until it has more of them.
 */
void flush();

} // namespace Vkm::OpenGL
