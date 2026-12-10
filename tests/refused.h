#pragma once

#include "vkm_log/assert.h"
#include "vkm_test/scratch.h"

namespace Vkm::OpenGLTest {

/// How a child given what a header rules out ends: stopped where the library's asserts run, and where they do not, returned, the call having done nothing.
constexpr Vkm::Test::Ended REFUSED =
    Vkm::Log::ASSERTS ? Vkm::Test::Ended::Stopped : Vkm::Test::Ended::Returned;

} // namespace Vkm::OpenGLTest
