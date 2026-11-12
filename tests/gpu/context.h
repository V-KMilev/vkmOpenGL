#pragma once

#include <functional>
#include <string>

namespace Vkm::OpenGLTest {

/**
 * @brief Give the test an OpenGL context of the version that vkmOpenGL needs, current on this thread, with no window, display or surface.
 *
 * A test that forks makes it in each child, because a child cannot use one made before the fork. When no device gives one, the test is skipped and says why, or fails with VKM_GPU_REQUIRED=1.
 */
void requireContext();

/**
 * @brief Give the test a context with a default framebuffer, an RGBA8 pbuffer of @p width x @p height.
 *
 * When the device gives none, the test is skipped or fails, as requireContext() says.
 */
void requireDefaultFramebuffer(int width, int height);

/**
 * @brief Replace the process's context with a new one, current and loaded.
 *
 * When no device gives one, the test is skipped or fails, as requireContext() says.
 */
void requireNewContext();

/**
 * @brief Replace the process's context with one made with KHR_no_error, current but not loaded.
 *
 * When no device gives one, the test is skipped or fails, as requireContext() says.
 */
void requireNoErrorContext();

/**
 * @brief Make no context current on this thread.
 *
 * A later requireContext() does not make it current again.
 */
void dropContext();

/**
 * @brief Check that a child process of this test can make its context.
 *
 * When it cannot, the test is skipped or fails, as requireContext() says.
 *
 * @param make What each of the test's children makes first.
 */
void requireChildContext(const std::function<void()>& make = requireContext);

} // namespace Vkm::OpenGLTest
