#pragma once

#include <functional>
#include <string>

namespace Vkm::OpenGLTest {

/**
 * @brief The context a GPU test runs in: an OpenGL context of the version vkmOpenGL needs, current on this thread, made through EGL's device platform with no window, no display and no surface.
 *
 * Made once a process, on first use: a test that forks makes it in each child, as one made before the fork is not the child's. With no device that can give one, the test is skipped, saying why, unless VKM_GPU_REQUIRED=1 asks the machine for one: then it fails.
 */
void requireContext();

/**
 * @brief The context with a default framebuffer: a @p width x @p height RGBA8 pbuffer, made current with it and kept until the process ends.
 *
 * Skipped, or failed under VKM_GPU_REQUIRED=1, as requireContext() is, when the device gives no pbuffer.
 */
void requireDefaultFramebuffer(int width, int height);

/**
 * @brief Replace the process's context with a new one, current and loaded, as a consumer that makes a second context after the first is gone does.
 *
 * Skipped, or failed under VKM_GPU_REQUIRED=1, as requireContext() is, when no device gives one.
 */
void requireNewContext();

/**
 * @brief Replace the process's context with one made with KHR_no_error, current and not loaded, as a launcher's switch may make one.
 *
 * Skipped, or failed under VKM_GPU_REQUIRED=1, as requireContext() is, when no device gives one.
 */
void requireNoErrorContext();

/**
 * @brief Make no context current on this thread, as a test of what a call with none does needs.
 *
 * The context stays the process's: requireContext() does not make it current again.
 */
void dropContext();

/**
 * @brief Require that a child the test forks can make its context, asked of a child that makes it and does nothing else.
 *
 * Where that child does not return, the test is skipped, or failed under VKM_GPU_REQUIRED=1, as requireContext() is. A child the test forks after it that ends in a way the test does not expect is then a failure, never a missing device.
 *
 * @param make What each of the test's children makes first: requireContext(), or requireDefaultFramebuffer() at the size they use.
 */
void requireChildContext(const std::function<void()>& make = requireContext);

} // namespace Vkm::OpenGLTest
