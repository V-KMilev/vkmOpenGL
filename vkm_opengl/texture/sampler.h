#pragma once

#include <cstdint>
#include <string>

#include "vkm_opengl/core/object.h"
#include "vkm_opengl/texture/sampling.h"

namespace Vkm::OpenGL {

/**
 * @brief A sampling held apart from any texture.
 *
 * Bound to a texture unit, it overrides the sampling of the texture bound there, so one texture can be read two ways at once from two units: a shadow map compared and read plain.
 */
class Sampler : public Object {
    public:
        /// No sampler: bound, it leaves the texture beside it reading as its own sampling says.
        Sampler();

        /**
         * @brief Make the sampler.
         *
         * @param label    What a debugger shows it as, cut to what the driver takes, as Object::adopt() says.
         * @param sampling How it reads every texture bound beside it.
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
         * @param slot The unit a shader's sampler names: the texture bound there reads through this.
         */
        void bindSlot(uint32_t slot) const;
};

} // namespace Vkm::OpenGL
