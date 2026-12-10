#define VKM_LOG_CATEGORY "TEXTURE"

#include "vkm_opengl/texture/sampling.h"

#include <algorithm>
#include <cmath>

#include "vkm_log/assert.h"

#include "vkm_opengl/detail/error_handle.h"
#include "vkm_opengl/detail/sampling.h"
#include "vkm_opengl/detail/state.h"

namespace Vkm::OpenGL {

namespace {

bool readsMipChain(GLenum filter) {
    return filter != GL_NEAREST && filter != GL_LINEAR;
}

bool wraps(GLenum wrap) {
    switch (wrap) {
        case GL_REPEAT:
        case GL_MIRRORED_REPEAT:
        case GL_CLAMP_TO_EDGE:
        case GL_CLAMP_TO_BORDER:
        case GL_MIRROR_CLAMP_TO_EDGE: return true;
        default:                      return false;
    }
}

bool compares(GLenum compare) {
    switch (compare) {
        case GL_NONE:
        case GL_NEVER:
        case GL_LESS:
        case GL_EQUAL:
        case GL_LEQUAL:
        case GL_GREATER:
        case GL_NOTEQUAL:
        case GL_GEQUAL:
        case GL_ALWAYS: return true;
        default:        return false;
    }
}

bool filters(GLenum filter, bool mipChain) {
    switch (filter) {
        case GL_NEAREST:
        case GL_LINEAR:                 return true;
        case GL_NEAREST_MIPMAP_NEAREST:
        case GL_LINEAR_MIPMAP_NEAREST:
        case GL_NEAREST_MIPMAP_LINEAR:
        case GL_LINEAR_MIPMAP_LINEAR:   return mipChain;
        default:                        return false;
    }
}

} // namespace

bool Sampling::operator==(const Sampling& other) const {
    return wrapS == other.wrapS
        && wrapT == other.wrapT
        && wrapR == other.wrapR
        && minFilter == other.minFilter
        && magFilter == other.magFilter
        && maxAnisotropy == other.maxAnisotropy
        && compare == other.compare;
}

bool samplingHeld(const Sampling& sampling) {
    const bool named = wraps(sampling.wrapS) && wraps(sampling.wrapT) && wraps(sampling.wrapR)
        && filters(sampling.minFilter, true) && filters(sampling.magFilter, false)
        && compares(sampling.compare);
    const bool held = VKM_GUARD(
        named,
        "a sampling that wraps 0x%x, 0x%x, 0x%x, filters 0x%x, 0x%x, compares 0x%x: one Sampling names not",
        sampling.wrapS,
        sampling.wrapT,
        sampling.wrapR,
        sampling.minFilter,
        sampling.magFilter,
        sampling.compare
    );
    if (!held) return false;
    return VKM_GUARD(
        std::isfinite(sampling.maxAnisotropy),
        "a sampling at an anisotropy of %g, not a finite degree",
        static_cast<double>(sampling.maxAnisotropy)
    );
}

float maxSupportedAnisotropy() {
    return state().maxAnisotropy;
}

void applySampling(Object::Kind kind, GLuint name, const Sampling& sampling) {
    const auto set = [kind, name](GLenum parameter, GLenum value) {
        const auto held = static_cast<GLint>(value);
        if (kind == Object::Kind::Sampler) VKM_OPENGL_CHECK(glSamplerParameteri(name, parameter, held));
        else                               VKM_OPENGL_CHECK(glTextureParameteri(name, parameter, held));
    };
    set(GL_TEXTURE_WRAP_S, sampling.wrapS);
    set(GL_TEXTURE_WRAP_T, sampling.wrapT);
    set(GL_TEXTURE_WRAP_R, sampling.wrapR);
    set(GL_TEXTURE_MIN_FILTER, sampling.minFilter);
    set(GL_TEXTURE_MAG_FILTER, sampling.magFilter);
    // The mode turns comparing on; the function says which way, and with none is GL's first, unread.
    const bool comparing = sampling.compare != GL_NONE;
    set(GL_TEXTURE_COMPARE_MODE, comparing ? GL_COMPARE_REF_TO_TEXTURE : GL_NONE);
    set(GL_TEXTURE_COMPARE_FUNC, comparing ? sampling.compare : GL_LEQUAL);
    // Without the extension the enum is an error, not a no-op.
    if (maxSupportedAnisotropy() <= 1.0f) return;
    const float asked  = std::clamp(sampling.maxAnisotropy, 1.0f, maxSupportedAnisotropy());
    const float degree = readsMipChain(sampling.minFilter) ? asked : 1.0f;
    if (kind == Object::Kind::Sampler) {
        VKM_OPENGL_CHECK(glSamplerParameterf(name, GL_TEXTURE_MAX_ANISOTROPY, degree));
    } else {
        VKM_OPENGL_CHECK(glTextureParameterf(name, GL_TEXTURE_MAX_ANISOTROPY, degree));
    }
}

} // namespace Vkm::OpenGL
