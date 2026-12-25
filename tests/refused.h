#pragma once

#include "vkm_log/assert.h"
#include "vkm_test/scratch.h"

namespace Vkm::OpenGLTest {

/// How a child process ends when it gives a call what its header rules out: with the library's asserts off, the call does nothing.
constexpr Vkm::Test::Ended REFUSED =
    Vkm::Log::ASSERTS ? Vkm::Test::Ended::Stopped : Vkm::Test::Ended::Returned;

} // namespace Vkm::OpenGLTest
