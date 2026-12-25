#pragma once

#include <cstdint>
#include <string>

#include "vkm_opengl/core/object.h"
#include "vkm_opengl/texture/sampling.h"

namespace Vkm::OpenGL {

/**
 * @brief A way to read a texture.
 *
 * Bound to a texture unit, it takes the place of the sampling that the unit's texture has of its own.
 */
class Sampler : public Object {
    public:
        /**
         * @brief Make an empty sampler.
         *
         * Bound to a unit, it leaves the texture there to its own sampling.
         */
        Sampler();

        /**
         * @brief Make the sampler.
         *
         * @param label    The name a GPU debugger shows.
         * @param sampling How every texture in the sampler's unit is read.
         */
        Sampler(const std::string& label, const Sampling& sampling);
        ~Sampler() override = default;

        Sampler(const Sampler& other) = delete;
        Sampler& operator=(const Sampler& other) = delete;

        Sampler(Sampler && other) noexcept = default;
        Sampler& operator=(Sampler && other) noexcept = default;

        /**
         * @brief Bind it to a texture unit.
         *
         * @param slot The texture unit. The texture bound there is read through this sampler.
         */
        void bindSlot(uint32_t slot) const;
};

} // namespace Vkm::OpenGL
