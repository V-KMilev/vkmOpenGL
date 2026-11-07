// How an InUseRing goes round every living texture and buffer, once a round, seen through the copies it asks of the driver.

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <utility>
#include <vector>

#include "vkm_opengl/buffer/buffer.h"
#include "vkm_opengl/buffer/in_use_ring.h"
#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/texture/multisample_texture.h"
#include "vkm_opengl/texture/texture.h"

#include "gpu/context.h"
#include "refused.h"
#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

using namespace Vkm::OpenGL;
using Vkm::OpenGLTest::REFUSED;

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

TEST("an InUseRing copies from every living texture once a round, of every kind, and counts a longer wait as one round") {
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
    std::vector<MultisampleTexture> sampled;
    sampled.emplace_back("samples", GL_RGBA8, 4, 4, 2);
    std::vector<GLuint> living = namesOf(textures);
    living.push_back(sampled.front().id());

    // The ring's own textures, made at this first touch, come after them all.
    InUseRing ring;
    CHECK(touched(ring, 3 * InUseRing::ROUND).textures == living);

    const std::vector<GLuint> round = touched(ring, STEP, STEPS).textures;
    CHECK(round.size() == living.size());
    for (const GLuint name : living) CHECK(timesIn(round, name) == 1u);
    CHECK(glGetError() == static_cast<GLenum>(GL_NO_ERROR));
}

TEST("an InUseRing takes a texture made amid a round into it, and one deleted gives up its turn and no other's") {
    Vkm::OpenGLTest::requireContext();
    watch();
    std::vector<Texture> textures;
    const TextureShape plain{GL_TEXTURE_2D, GL_RGBA8, 4, 4};
    for (int made = 0; made < 4; ++made) textures.emplace_back("plain", plain);
    InUseRing ring;
    touched(ring, InUseRing::ROUND);

    // Two copied from in this round, then the first deleted: the third is next.
    std::vector<GLuint> copied;
    for (int step = 0; step < STEPS && copied.size() < 2; ++step) {
        const std::vector<GLuint> some = touched(ring, STEP).textures;
        copied.insert(copied.end(), some.begin(), some.end());
    }
    REQUIRE(copied == std::vector<GLuint>{textures[0].id(), textures[1].id()});
    // Made before the deletion, as the driver may hand a deleted name out again.
    textures.emplace_back("joined", plain);
    textures.erase(textures.begin());
    std::vector<GLuint> next;
    for (int step = 0; step < STEPS && next.empty(); ++step) next = touched(ring, STEP).textures;
    CHECK(next == std::vector<GLuint>{textures[1].id()});

    const std::vector<GLuint> round = touched(ring, STEP, STEPS).textures;
    for (const GLuint name : namesOf(textures)) CHECK(timesIn(round, name) == 1u);
    CHECK(glGetError() == static_cast<GLenum>(GL_NO_ERROR));
}

TEST("an InUseRing makes the texture that a format is copied into at the touch after the format comes, and none at its turns") {
    Vkm::OpenGLTest::requireContext();
    watch();
    InUseRing ring;
    std::vector<Texture> textures;
    textures.emplace_back("first", TextureShape{GL_TEXTURE_2D, GL_RGBA8, 4, 4});
    CHECK(touched(ring, std::chrono::nanoseconds(0)).made == 1);

    // A new format and one met before, then a deletion before them all, which moves them down a place.
    textures.emplace_back("new_format", TextureShape{GL_TEXTURE_2D, GL_R8, 4, 4});
    textures.emplace_back("same_format", TextureShape{GL_TEXTURE_2D, GL_RGBA8, 8, 8});
    textures.erase(textures.begin());
    CHECK(touched(ring, std::chrono::nanoseconds(0)).made == 1);
    const Seen round = touched(ring, InUseRing::ROUND);
    CHECK(round.made == 0);
    CHECK(round.textures == namesOf(textures));
}

TEST("an InUseRing copies from every living buffer once a round, one smaller than a word too, and one made amid a round joins it") {
    Vkm::OpenGLTest::requireContext();
    watch();
    InUseRing ring;
    std::vector<Buffer> buffers;
    buffers.emplace_back("small", 2u);
    buffers.emplace_back("large", 64u);
    buffers.emplace_back("last", 4u);
    CHECK(touched(ring, InUseRing::ROUND).buffers == namesOf(buffers));

    touched(ring, STEP, STEPS / 2);
    buffers.emplace_back("joined", 16u);
    const std::vector<GLuint> round = touched(ring, STEP, STEPS).buffers;
    for (const GLuint name : namesOf(buffers)) CHECK(timesIn(round, name) == 1u);
    CHECK(glGetError() == static_cast<GLenum>(GL_NO_ERROR));
}

TEST("an InUseRing copies nothing in no time, and nothing of its own") {
    Vkm::OpenGLTest::requireContext();
    watch();
    InUseRing ring;
    const Seen alone = touched(ring, InUseRing::ROUND);
    CHECK(alone.textures.empty());
    CHECK(alone.buffers.empty());

    const Texture texture("only", TextureShape{GL_TEXTURE_2D, GL_RGBA8, 4, 4});
    CHECK(touched(ring, std::chrono::nanoseconds(0)).textures.empty());
    CHECK(touched(ring, InUseRing::ROUND).textures == std::vector<GLuint>{texture.id()});
}

TEST("an InUseRing refuses a negative time and copies nothing") {
    Vkm::OpenGLTest::requireChildContext();
    const Vkm::Test::Ended ended = Vkm::Test::inChild([] {
        Vkm::OpenGLTest::requireContext();
        watch();
        const Texture texture("only", TextureShape{GL_TEXTURE_2D, GL_RGBA8, 4, 4});
        InUseRing ring;
        const Seen seen = touched(ring, -InUseRing::ROUND);
        CHECK(seen.textures.empty());
        CHECK(seen.buffers.empty());
    });
    CHECK(ended == REFUSED);
    const char* refusal = "an InUseRing given -60000000000 ns since its last touch, a negative time";
    CHECK(Vkm::Test::countInLog(refusal) == 1);
}
