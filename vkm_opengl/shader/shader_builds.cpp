#define VKM_LOG_CATEGORY "SHADER"

#include "vkm_opengl/shader/shader_builds.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <string>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include "vkm_log/logger.h"

#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/detail/error_handle.h"
#include "vkm_opengl/detail/shader_preprocess.h"
#include "vkm_opengl/detail/shader_registry.h"
#include "vkm_opengl/detail/state.h"
#include "vkm_opengl/shader/shader_base.h"

namespace Vkm::OpenGL {

namespace {

constexpr GLuint COMPILER_THREADS = 0xFFFFFFFF;  ///< The extension's value for as many as the driver likes.

std::vector<ShaderBase*>& liveShaders() {
    // In the order they were made, so that two reload logs read the same way.
    static std::vector<ShaderBase*> s_shaders;
    return s_shaders;
}

using Writes = std::unordered_map<std::string, std::filesystem::file_time_type>;

struct Walk {
    std::string root;
    Writes      writes;
};

Walk& lastWalk() {
    static Walk s_walk;
    return s_walk;
}

Writes writesUnder(const std::string& directory) {
    std::error_code ec;
    const auto options = std::filesystem::directory_options::skip_permission_denied;
    std::filesystem::recursive_directory_iterator it(directory, options, ec);
    // A packaged build has no sources on disk, and so never reloads.
    if (ec) return {};

    Writes writes;
    for (; it != std::filesystem::end(it); it.increment(ec)) {
        std::error_code entryEc;
        if (!it->is_regular_file(entryEc) || entryEc) continue;

        const auto written = it->last_write_time(entryEc);
        if (entryEc) continue;

        writes.emplace(it->path().string(), written);
    }
    // A walk cut short, e.g. because a folder was deleted during it, gives none either.
    if (ec) return {};
    return writes;
}

std::vector<std::string> changedFiles(const Writes& before, const Writes& now) {
    std::vector<std::string> changed;
    for (const auto& [path, written] : now) {
        const auto seen = before.find(path);
        if (seen == before.end() || seen->second != written) changed.push_back(canonicalPath(path));
    }
    for (const auto& [path, written] : before) {
        if (now.find(path) == now.end()) changed.push_back(canonicalPath(path));
    }
    return changed;
}

} // namespace

void registerShader(ShaderBase& shader) {
    liveShaders().push_back(&shader);
}

void unregisterShader(const ShaderBase& shader) {
    // A shader that its constructor refused was never registered.
    std::vector<ShaderBase*>& shaders = liveShaders();
    const auto held = std::find(shaders.begin(), shaders.end(), &shader);
    if (held != shaders.end()) shaders.erase(held);
}

bool anyShaderLive() {
    return !liveShaders().empty();
}

void waitForCompiles() {
    const auto begun = std::chrono::steady_clock::now();
    bool said = false;
    while (countShaders().compiling > 0) {
        if (!said && std::chrono::steady_clock::now() - begun > std::chrono::seconds(1)) {
            LOG_WARNING("The driver has not finished the programs it compiles in a second; waiting on");
            said = true;
        }
        // Asleep, so that the driver's threads have the core.
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

bool compileInParallel() {
    if (GLAD_GL_KHR_parallel_shader_compile) {
        VKM_OPENGL_CHECK(glMaxShaderCompilerThreadsKHR(COMPILER_THREADS));
        state().parallelCompile = true;
    } else if (GLAD_GL_ARB_parallel_shader_compile) {
        VKM_OPENGL_CHECK(glMaxShaderCompilerThreadsARB(COMPILER_THREADS));
        state().parallelCompile = true;
    }
    return state().parallelCompile;
}

ShaderCount countShaders() {
    ShaderCount count;
    for (const ShaderBase* shader : liveShaders()) {
        ++count.live;
        if (shader->compiling()) ++count.compiling;
        if (!shader->checked()) ++count.unchecked;
    }
    return count;
}

bool startNextShader() {
    for (const ShaderBase* shader : liveShaders()) {
        if (shader->startBuild()) return true;
    }
    return false;
}

bool checkNextShader() {
    if (countShaders().compiling > 0) return false;
    for (const ShaderBase* shader : liveShaders()) {
        if (shader->checked()) continue;
        shader->finishBuild();
        return true;
    }
    return false;
}

uint32_t reloadChangedShaders() {
    const std::string root = shaderSources().root.string();
    if (root.empty()) return 0;
    Writes now = writesUnder(root);
    if (now.empty()) return 0;

    Walk& last = lastWalk();
    const Writes before = std::exchange(last.writes, std::move(now));
    // With no earlier walk of this root there is nothing to compare to.
    if (std::exchange(last.root, root) != root) return 0;
    const std::vector<std::string> changed = changedFiles(before, last.writes);
    if (changed.empty()) return 0;

    uint32_t reloaded = 0;
    uint32_t failed   = 0;
    for (ShaderBase* shader : liveShaders()) {
        if (!shader->dependsOn(changed)) continue;
        if (shader->tryRecompile()) ++reloaded;
        else                        ++failed;
    }

    if (failed > 0) {
        LOG_WARNING("Reloaded %u shader(s); %u kept their previous program", reloaded, failed);
    } else {
        LOG_INFO("Reloaded %u shader(s)", reloaded);
    }
    return reloaded;
}

} // namespace Vkm::OpenGL
