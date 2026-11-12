#pragma once

namespace Vkm::OpenGL {

constexpr int OPENGL_MAJOR = 4;  ///< The oldest OpenGL this library runs on, core profile. Ask the window or the device for this version.
constexpr int OPENGL_MINOR = 5;

constexpr int GLSL_VERSION = OPENGL_MAJOR * 100 + OPENGL_MINOR * 10;  ///< 450 for 4.5.

} // namespace Vkm::OpenGL
