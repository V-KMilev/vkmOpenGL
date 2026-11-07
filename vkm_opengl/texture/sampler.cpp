#include "vkm_opengl/texture/sampler.h"

#include "vkm_opengl/detail/error_handle.h"
#include "vkm_opengl/detail/sampling.h"

namespace Vkm::OpenGL {

Sampler::Sampler() : Object(Kind::Sampler) {}

Sampler::Sampler(const std::string& label, const Sampling& sampling) : Object(Kind::Sampler) {
    if (!samplingHeld(sampling)) return;
    GLuint sampler = 0;
    VKM_OPENGL_CHECK(glCreateSamplers(1, &sampler));
    if (!adopt(sampler, label)) return;
    applySampling(Kind::Sampler, sampler, sampling);
}

void Sampler::bindSlot(uint32_t slot) const {
    VKM_OPENGL_CHECK(glBindSampler(slot, id()));
}

} // namespace Vkm::OpenGL
