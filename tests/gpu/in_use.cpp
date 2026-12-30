// How an InUseRing goes round every living texture and buffer, once a round, seen through the copies it asks of the driver.

#include <algorithm>
#include <chrono>
#include <utility>
#include <vector>

#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/buffer/in_use_ring.h"
#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/texture/multisample_texture.h"
#include "vkm_opengl/texture/texture.h"

#include "gpu/context.h"
#include "vkm_test/check.h"

using namespace Vkm::OpenGL;

namespace {

constexpr int STEPS = 1000;  ///< Frames in a round, each of the same length, which divides the round exactly.

constexpr std::chrono::nanoseconds STEP = std::chrono::nanoseconds(InUseRing::ROUND) / STEPS;

struct Seen {
    std::vector<GLuint> textures;  ///< Copied from, in turn.
    std::vector<GLuint> buffers;   ///< Copied from, in turn.
    int                 made = 0;  ///< Textures made.
};

Seen g_seen;

PFNGLCOPYIMAGESUBDATAPROC       g_copyImage      = nullptr;  ///< The driver's, which the watchers below call on.
PFNGLCOPYNAMEDBUFFERSUBDATAPROC g_copyBuffer     = nullptr;
PFNGLCREATETEXTURESPROC         g_createTextures = nullptr;

void GLAD_API_PTR copyingImage(
    GLuint from,
    GLenum fromTarget,
    GLint fromLevel,
    GLint fromX,
    GLint fromY,
    GLint fromZ,
    GLuint into,
    GLenum intoTarget,
    GLint intoLevel,
    GLint intoX,
    GLint intoY,
    GLint intoZ,
    GLsizei width,
    GLsizei height,
    GLsizei depth
) {
    g_seen.textures.push_back(from);
    g_copyImage(
        from,
        fromTarget,
        fromLevel,
        fromX,
        fromY,
        fromZ,
        into,
        intoTarget,
        intoLevel,
        intoX,
        intoY,
        intoZ,
        width,
        height,
        depth
    );
}

void GLAD_API_PTR copyingBuffer(
    GLuint from,
    GLuint into,
    GLintptr fromOffset,
    GLintptr intoOffset,
    GLsizeiptr bytes
) {
    g_seen.buffers.push_back(from);
    g_copyBuffer(from, into, fromOffset, intoOffset, bytes);
}

void GLAD_API_PTR creatingTextures(GLenum target, GLsizei count, GLuint* names) {
    g_seen.made += count;
    g_createTextures(target, count, names);
}

// Watched from here on, for the rest of the test's process.
void watch() {
    g_copyImage                   = glad_glCopyImageSubData;
    g_copyBuffer                  = glad_glCopyNamedBufferSubData;
    g_createTextures              = glad_glCreateTextures;
    glad_glCopyImageSubData       = copyingImage;
    glad_glCopyNamedBufferSubData = copyingBuffer;
    glad_glCreateTextures         = creatingTextures;
}

// What @p steps touches of @p elapsed each asked of the driver.
Seen touched(InUseRing& ring, std::chrono::nanoseconds elapsed, int steps = 1) {
    g_seen = {};
    for (int step = 0; step < steps; ++step) ring.touch(elapsed);
    return std::exchange(g_seen, {});
}

template <typename Object>
std::vector<GLuint> namesOf(const std::vector<Object>& objects) {
    std::vector<GLuint> names;
    for (const Object& object : objects) names.push_back(object.id());
    return names;
}

size_t timesIn(const std::vector<GLuint>& names, GLuint name) {
    return static_cast<size_t>(std::count(names.begin(), names.end(), name));
}

} // namespace

TEST("an InUseRing copies from every living texture and buffer once a round") {
    Vkm::OpenGLTest::requireContext();
    watch();
    // Every kind and the copies' hard cases: depth, stencil, blocks, a level smaller than a block and samples.
    std::vector<Texture> textures;
    textures.emplace_back("plain", TextureShape{GL_TEXTURE_2D, GL_RGBA8, 8, 8});
    textures.emplace_back("array", TextureShape{GL_TEXTURE_2D_ARRAY, GL_RG16F, 4, 4, 3});
    textures.emplace_back("volume", TextureShape{GL_TEXTURE_3D, GL_R8, 4, 4, 4});
    textures.emplace_back("cube", TextureShape{GL_TEXTURE_CUBE_MAP, GL_RGBA16F, 4, 4, 1, 3});
    textures.emplace_back("cubes", TextureShape{GL_TEXTURE_CUBE_MAP_ARRAY, GL_R11F_G11F_B10F, 4, 4, 2});
    textures.emplace_back("depth", TextureShape{GL_TEXTURE_2D, GL_DEPTH_COMPONENT32F, 8, 8});
    textures.emplace_back("stencil", TextureShape{GL_TEXTURE_2D, GL_DEPTH24_STENCIL8, 8, 8});
    textures.emplace_back("blocks", TextureShape{GL_TEXTURE_2D, GL_COMPRESSED_RED_RGTC1, 8, 8});
    textures.emplace_back("small_blocks", TextureShape{GL_TEXTURE_2D, GL_COMPRESSED_RGBA_BPTC_UNORM, 2, 2});
    textures.emplace_back("plain_again", TextureShape{GL_TEXTURE_2D, GL_RGBA8, 16, 16});
    const MultisampleTexture samples("samples", GL_RGBA8, 4, 4, 2);
    // The first is smaller than the word that a copy takes.
    std::vector<Buffer> buffers;
    buffers.emplace_back("small", 2u);
    buffers.emplace_back("large", 64u);
    std::vector<GLuint> living = namesOf(textures);
    living.push_back(samples.id());

    // The ring's own buffer and textures come after them all, and a longer wait counts as one round.
    InUseRing ring;
    const Seen first = touched(ring, 3 * InUseRing::ROUND);
    CHECK(first.textures == living);
    CHECK(first.buffers == namesOf(buffers));

    const auto checkRound = [&ring, &buffers](const std::vector<GLuint>& names) {
        const Seen round = touched(ring, STEP, STEPS);
        CHECK(round.textures.size() == names.size());
        for (const GLuint name : names) CHECK(timesIn(round.textures, name) == 1u);
        for (const GLuint name : namesOf(buffers)) CHECK(timesIn(round.buffers, name) == 1u);
    };
    checkRound(living);

    // Two copied from in this round, then the first deleted: the third is next.
    std::vector<GLuint> copied;
    for (int step = 0; step < STEPS && copied.size() < 2; ++step) {
        const std::vector<GLuint> some = touched(ring, STEP).textures;
        copied.insert(copied.end(), some.begin(), some.end());
    }
    REQUIRE(copied == std::vector<GLuint>{living[0], living[1]});
    // Made before the deletion, as the driver may hand a deleted name out again.
    textures.emplace_back("joined", TextureShape{GL_TEXTURE_2D, GL_RGBA8, 4, 4});
    buffers.emplace_back("joined", 16u);
    textures.erase(textures.begin());
    std::vector<GLuint> next;
    for (int step = 0; step < STEPS && next.empty(); ++step) next = touched(ring, STEP).textures;
    CHECK(next == std::vector<GLuint>{living[2]});

    living = namesOf(textures);
    living.push_back(samples.id());
    checkRound(living);
    CHECK(glGetError() == static_cast<GLenum>(GL_NO_ERROR));
}
