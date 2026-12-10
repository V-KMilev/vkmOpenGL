#pragma once

#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/object.h"
#include "vkm_opengl/texture/sampling.h"

namespace Vkm::OpenGL {

/**
 * @brief Whether each of @p sampling's values is one Sampling names: a guard, which with the library's asserts off logs one that is not.
 *
 * @param sampling What a texture, a view or a sampler is to read by.
 * @return Whether it is to be set.
 */
[[nodiscard]] bool samplingHeld(const Sampling& sampling);

/**
 * @brief Set @p sampling on @p name, a texture's or a sampler's.
 *
 * A filter that reads level 0 alone takes no anisotropy: it has no level choice to correct, and taps across a texture left unfiltered would soften the edges it keeps.
 *
 * @param kind     Object::Kind::Texture, for a texture or a view, or Object::Kind::Sampler.
 * @param name     The texture or the sampler.
 * @param sampling Set whole, whatever GL holds.
 */
void applySampling(Object::Kind kind, GLuint name, const Sampling& sampling);

} // namespace Vkm::OpenGL
