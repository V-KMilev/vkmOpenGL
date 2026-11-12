#pragma once

namespace Vkm::OpenGL {

constexpr int OPENGL_MAJOR = 4;  ///< With OPENGL_MINOR, the OpenGL this library needs, core profile: the oldest context it calls into, stated here alone. A consumer asks its window or device for it, and the preprocessor's `#version` follows it.
constexpr int OPENGL_MINOR = 5;  ///< See OPENGL_MAJOR.

constexpr int GLSL_VERSION = OPENGL_MAJOR * 100 + OPENGL_MINOR * 10;  ///< In GLSL's form: 450 for 4.5.

} // namespace Vkm::OpenGL
