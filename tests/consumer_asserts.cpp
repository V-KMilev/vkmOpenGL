#undef NDEBUG

// A header template's assert in a consumer whose own asserts are on: NDEBUG is undefined above, so this file's asserts are on whatever the build type.

#include <cstdint>

#include "vkm_opengl/buffer/block.h"

#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

TEST("with the consumer's asserts on, a prefix sent past its block stops the program") {
    // Refused before the buffer is made, which with no context current would end the child another way.
    const Vkm::Test::Ended ended = Vkm::Test::inChild([] {
        Vkm::OpenGL::Block<uint32_t> block("refused");
        block.sendPrefix(1u, sizeof(uint32_t) + 1);
    });
    CHECK(ended == Vkm::Test::Ended::Stopped);
}
