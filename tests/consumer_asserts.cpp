#undef NDEBUG

// A consumer whose asserts are on, whatever the build type.

#include <cstdint>

#include "vkm_opengl/buffer/block.h"

#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

TEST("a prefix longer than its block stops a program whose own asserts are on") {
    // Refused before it makes a buffer, which would need a context.
    const Vkm::Test::Ended ended = Vkm::Test::inChild([] {
        Vkm::OpenGL::Block<uint32_t> block("refused");
        block.sendPrefix(1u, sizeof(uint32_t) + 1);
    });
    CHECK(ended == Vkm::Test::Ended::Stopped);
}
