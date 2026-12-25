#pragma once

#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/object.h"
#include "vkm_opengl/texture/sampling.h"

namespace Vkm::OpenGL {

/**
 * @brief Check that each value of @p sampling is one that Sampling allows (VKM_GUARD).
 *
 * @param sampling What is about to be set.
 * @return Whether it may be set.
 */
[[nodiscard]] bool samplingHeld(const Sampling& sampling);

/**
 * @brief Set @p sampling on a texture or a sampler.
 *
 * Every value is sent, whatever GL holds already.
 *
 * A filter that reads level 0 alone gets no anisotropy, which would soften edges that an unfiltered texture is meant to keep.
 *
 * @param kind     Object::Kind::Texture for a texture or a view, or Object::Kind::Sampler.
 * @param name     The GL name of the texture or the sampler.
 * @param sampling How it reads.
 */
void applySampling(Object::Kind kind, GLuint name, const Sampling& sampling);

} // namespace Vkm::OpenGL
