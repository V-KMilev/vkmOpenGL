// What each type can be asked, known as it compiles.

#include <type_traits>
#include <utility>

#include "vkm_opengl/shader/compute_shader.h"
#include "vkm_opengl/shader/shader.h"
#include "vkm_opengl/texture/multisample_texture.h"
#include "vkm_opengl/texture/texture.h"

#include "vkm_test/check.h"

namespace {

template <typename T, typename = void>
constexpr bool BINDS = false;  ///< Whether a T can be bound for the draws that follow.

template <typename T>
constexpr bool BINDS<T, std::void_t<decltype(std::declval<const T&>().bind())>> = true;

template <typename T, typename = void>
constexpr bool TAKES_PIXELS = false;  ///< Whether a T can be uploaded to, or have mipmaps made.

template <typename T>
constexpr bool TAKES_PIXELS<T, std::void_t<decltype(
    std::declval<T&>().upload(0u, GLenum{}, GLenum{}, nullptr)
)>> = true;

template <typename T, typename = void>
constexpr bool SETS_UNIFORMS = false;  ///< Whether a T can have a uniform set.

template <typename T>
constexpr bool SETS_UNIFORMS<T, std::void_t<decltype(std::declval<T&>().setUniform1f("", 0.0f))>> = true;

} // namespace

TEST("a graphics program binds for the draws that follow, and a compute program binds only as it is dispatched") {
    CHECK(BINDS<Vkm::OpenGL::Shader>);
    CHECK(!BINDS<Vkm::OpenGL::ComputeShader>);
}

TEST("a texture takes pixels, and a multisampled texture cannot be given any") {
    CHECK(TAKES_PIXELS<Vkm::OpenGL::Texture>);
    CHECK(!TAKES_PIXELS<Vkm::OpenGL::MultisampleTexture>);
}

TEST("what an object holds on the GPU is written only through one that is not const: a texture's pixels, a program's uniforms") {
    CHECK(!TAKES_PIXELS<const Vkm::OpenGL::Texture>);
    CHECK(SETS_UNIFORMS<Vkm::OpenGL::ComputeShader>);
    CHECK(!SETS_UNIFORMS<const Vkm::OpenGL::ComputeShader>);
}
