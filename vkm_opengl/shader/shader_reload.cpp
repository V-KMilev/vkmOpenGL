#define VKM_LOG_CATEGORY "SHADER"

#include "vkm_opengl/shader/shader_reload.h"

#include <algorithm>
#include <filesystem>
#include <string>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

#include "vkm_log/logger.h"

#include "vkm_opengl/detail/shader_preprocess.h"
#include "vkm_opengl/detail/shader_registry.h"
#include "vkm_opengl/shader/shader_base.h"

namespace Vkm::OpenGL {

namespace {

std::vector<ShaderBase*>& liveShaders() {
    // In construction order: walked far more often than edited, and in a stable order so two reload logs read the same way.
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
    // None for a folder missing or unreadable: a packaged build with no sources on disk never reloads.
    if (ec) return {};

    Writes writes;
    for (; it != std::filesystem::end(it); it.increment(ec)) {
        std::error_code entryEc;
        if (!it->is_regular_file(entryEc) || entryEc) continue;

        const auto written = it->last_write_time(entryEc);
        if (entryEc) continue;

        writes.emplace(it->path().string(), written);
    }
    // Nor for a walk cut short, as by a folder deleted under it.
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
    // One refused as it was made was never registered.
    std::vector<ShaderBase*>& shaders = liveShaders();
    const auto held = std::find(shaders.begin(), shaders.end(), &shader);
    if (held != shaders.end()) shaders.erase(held);
}

bool anyShaderLive() {
    return !liveShaders().empty();
}

ShaderCount countShaders() {
    ShaderCount count;
    for (const ShaderBase* shader : liveShaders()) {
        ++count.live;
        if (!shader->ready()) ++count.compiling;
        if (!shader->checked()) ++count.unchecked;
    }
    return count;
}

bool checkNextShader() {
    for (const ShaderBase* shader : liveShaders()) {
        if (shader->checked() || !shader->ready()) continue;
        shader->finishLink();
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
    // A poll that finds files under a root the last did not walk only notes where it starts: it has no earlier walk of that root to tell a change by.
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
