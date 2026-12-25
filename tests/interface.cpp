// Which calls each type has, known when this file compiles.

#include <type_traits>
#include <utility>

#include "vkm_opengl/shader/compute_shader.h"
#include "vkm_opengl/shader/shader.h"
#include "vkm_opengl/texture/multisample_texture.h"
#include "vkm_opengl/texture/texture.h"

#include "vkm_test/check.h"

namespace {

template <typename T, typename = void>
constexpr bool BINDS = false;

template <typename T>
constexpr bool BINDS<T, std::void_t<decltype(std::declval<const T&>().bind())>> = true;

template <typename T, typename = void>
constexpr bool TAKES_PIXELS = false;

template <typename T>
constexpr bool TAKES_PIXELS<T, std::void_t<decltype(
    std::declval<T&>().upload(0u, GLenum{}, GLenum{}, nullptr)
)>> = true;

template <typename T, typename = void>
constexpr bool SETS_UNIFORMS = false;

template <typename T>
constexpr bool SETS_UNIFORMS<T, std::void_t<decltype(std::declval<T&>().setUniform1f("", 0.0f))>> = true;

} // namespace

TEST("a graphics program can be bound and a compute program cannot") {
    CHECK(BINDS<Vkm::OpenGL::Shader>);
    CHECK(!BINDS<Vkm::OpenGL::ComputeShader>);
}

TEST("pixels can be uploaded to a texture but not to a multisampled one") {
    CHECK(TAKES_PIXELS<Vkm::OpenGL::Texture>);
    CHECK(!TAKES_PIXELS<Vkm::OpenGL::MultisampleTexture>);
}

TEST("a const texture takes no pixels and a const program takes no uniforms") {
    CHECK(!TAKES_PIXELS<const Vkm::OpenGL::Texture>);
    CHECK(SETS_UNIFORMS<Vkm::OpenGL::ComputeShader>);
    CHECK(!SETS_UNIFORMS<const Vkm::OpenGL::ComputeShader>);
}
