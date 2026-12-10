#pragma once

// A wait on the GPU's side, for a test of what the CPU may do before the GPU is done.

namespace Vkm::OpenGLTest {

/// The steps late() takes, each waiting on the last: at no more than a few billion a second, a GPU's clock, at least a quarter of a millisecond, where the CPU's next calls take microseconds.
constexpr int SPINS = 1 << 20;

/// GLSL: late() takes `spins` steps and answers 0 where `mask` is 0, as a test sets both, so what a shader does with its answer cannot start before the steps end.
constexpr const char* LATE = R"(uniform int spins;
uniform int mask;
uint late() {
    uint x = 1u;
    for (int i = 0; i < spins; ++i) x = x * 1664525u + 1013904223u;
    return x & uint(mask);
}
)";

} // namespace Vkm::OpenGLTest
