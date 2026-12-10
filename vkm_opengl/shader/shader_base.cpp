#define VKM_LOG_CATEGORY "SHADER"

#include "vkm_opengl/shader/shader_base.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <stdexcept>
#include <utility>

#include "vkm_log/assert.h"
#include "vkm_log/logger.h"

#include "vkm_opengl/detail/error_handle.h"
#include "vkm_opengl/detail/shader_preprocess.h"
#include "vkm_opengl/detail/shader_registry.h"
#include "vkm_opengl/detail/state.h"

namespace fs = std::filesystem;

namespace Vkm::OpenGL {

namespace {

constexpr GLuint COMPILER_THREADS = 1;  ///< The driver's threads compileInParallel() asks for: at two, a driver's compile thread was measured reading freed memory on a start that built its programs anew.

struct Stage {
    GLenum      type = GL_NONE;
    std::string source;
};

Stage readStage(
    GLenum type,
    const fs::path& file,
    const std::vector<std::string>& defines,
    std::vector<std::string>& read
) {
    return Stage{type, preprocessShaderSource(file.string(), defines, read)};
}

std::vector<Stage> readStages(
    const fs::path& folder,
    bool compute,
    const std::vector<std::string>& defines,
    std::vector<std::string>& read
) {
    if (compute) {
        return {readStage(GL_COMPUTE_SHADER, folder / "compute.shader", defines, read)};
    }
    std::vector<Stage> stages = {
        readStage(GL_VERTEX_SHADER, folder / "vertex.shader", defines, read),
        readStage(GL_FRAGMENT_SHADER, folder / "fragment.shader", defines, read),
    };
    const fs::path geometry = folder / "geometry.shader";
    if (fs::exists(geometry)) stages.push_back(readStage(GL_GEOMETRY_SHADER, geometry, defines, read));
    return stages;
}

void deleteStages(const std::vector<GLuint>& stages) {
    for (const GLuint stage : stages) VKM_OPENGL_CHECK(glDeleteShader(stage));
}

std::vector<GLuint> startProgram(GLuint program, const std::vector<Stage>& stages) {
    std::vector<GLuint> started;
    started.reserve(stages.size());
    for (const Stage& stage : stages) {
        GLuint shader = 0;
        VKM_OPENGL_CHECK(shader = glCreateShader(stage.type));
        const char* source = stage.source.c_str();
        VKM_OPENGL_CHECK(glShaderSource(shader, 1, &source, nullptr));
        VKM_OPENGL_CHECK(glCompileShader(shader));
        VKM_OPENGL_CHECK(glAttachShader(program, shader));
        started.push_back(shader);
    }
    VKM_OPENGL_CHECK(glLinkProgram(program));
    return started;
}

const char* stageName(GLint type) {
    switch (type) {
        case GL_VERTEX_SHADER:   return "vertex";
        case GL_FRAGMENT_SHADER: return "fragment";
        case GL_GEOMETRY_SHADER: return "geometry";
        case GL_COMPUTE_SHADER:  return "compute";
        default:                 return "unknown";
    }
}

std::string withSources(std::string log, const std::vector<std::string>& files) {
    if (log.empty() || log.back() != '\n') log += '\n';
    log += "Its files by number: 0 the version, the prelude and the defines";
    for (size_t i = 0; i < files.size(); ++i) {
        log += ", " + std::to_string(i + 1) + " '" + files[i] + "'";
    }
    return log;
}

void checkProgram(
    GLuint program,
    const std::vector<GLuint>& stages,
    const std::string& name,
    const std::vector<std::string>& files
) {
    // Asking a stage or the program for its status waits for the driver to finish it.
    for (const GLuint stage : stages) {
        GLint compiled = GL_FALSE;
        VKM_OPENGL_CHECK(glGetShaderiv(stage, GL_COMPILE_STATUS, &compiled));
        if (compiled == GL_TRUE) continue;
        GLint type   = 0;
        GLint length = 0;
        VKM_OPENGL_CHECK(glGetShaderiv(stage, GL_SHADER_TYPE, &type));
        VKM_OPENGL_CHECK(glGetShaderiv(stage, GL_INFO_LOG_LENGTH, &length));
        std::string log(static_cast<size_t>(length), '\0');
        VKM_OPENGL_CHECK(glGetShaderInfoLog(stage, length, &length, log.data()));
        log.resize(static_cast<size_t>(length));
        deleteStages(stages);
        const std::string kind = stageName(type);
        throw std::runtime_error(
            "Shader '" + name + "' failed to compile its " + kind + " stage: " + withSources(log, files)
        );
    }

    GLint linked = GL_FALSE;
    VKM_OPENGL_CHECK(glGetProgramiv(program, GL_LINK_STATUS, &linked));
    deleteStages(stages);
    if (linked == GL_TRUE) return;
    GLint length = 0;
    VKM_OPENGL_CHECK(glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length));
    std::string log(static_cast<size_t>(length), '\0');
    VKM_OPENGL_CHECK(glGetProgramInfoLog(program, length, &length, log.data()));
    log.resize(static_cast<size_t>(length));
    throw std::runtime_error("Shader '" + name + "' failed to link: " + withSources(log, files));
}

std::string labelOf(const std::string& folder, const std::vector<std::string>& defines) {
    // "shaders/sky/" has no filename(): its parent_path() is the folder.
    const fs::path path(folder);
    std::string label = (path.has_filename() ? path : path.parent_path()).filename().string();
    for (const std::string& name : defines) label += "+" + name;
    return label;
}

} // namespace

ShaderBase::ShaderBase(const std::string& folder, std::vector<std::string> defines, Pipeline pipeline)
    : Object(Kind::Program)
    , m_folder((shaderSources().root / folder).string())
    , m_defines(std::move(defines))
    , m_pipeline(pipeline)
    , m_name(labelOf(folder, m_defines))
{
    if (!definesHeld(folder, m_defines)) return;
    const std::vector<Stage> stages = readStages(
        m_folder,
        m_pipeline == Pipeline::Compute,
        m_defines,
        m_read
    );
    GLuint program = 0;
    VKM_OPENGL_CHECK(program = glCreateProgram());
    // Named before its link starts: a driver may wait for a link in flight to label it, which would build every program on this thread.
    if (!take(program)) return;
    m_stages = startProgram(program, stages);
    if (!state().parallelCompile) finishLink();
    registerShader(*this);
}

ShaderBase::~ShaderBase() {
    unregisterShader(*this);
    deleteStages(m_stages);
}

bool ShaderBase::compileInParallel() {
    if (GLAD_GL_KHR_parallel_shader_compile) {
        VKM_OPENGL_CHECK(glMaxShaderCompilerThreadsKHR(COMPILER_THREADS));
        state().parallelCompile = true;
    } else if (GLAD_GL_ARB_parallel_shader_compile) {
        VKM_OPENGL_CHECK(glMaxShaderCompilerThreadsARB(COMPILER_THREADS));
        state().parallelCompile = true;
    }
    return state().parallelCompile;
}

bool ShaderBase::ready() const {
    if (m_stages.empty() || !state().parallelCompile) return true;
    GLint done = GL_FALSE;
    VKM_OPENGL_CHECK(glGetProgramiv(id(), GL_COMPLETION_STATUS_KHR, &done));
    return done == GL_TRUE;
}

void ShaderBase::bind() const {
    if (!named(__func__)) return;
    finishLink();
    useProgram(id());
}

void ShaderBase::finishLink() const {
    if (m_stages.empty()) return;
    const std::vector<GLuint> stages = std::exchange(m_stages, {});
    checkProgram(id(), stages, m_name, m_read);
    LOG_DEBUG("Shader '%s' linked", m_name.c_str());
}

bool ShaderBase::tryRecompile() {
    GLuint program = 0;
    m_read.clear();
    try {
        const std::vector<Stage> stages = readStages(
            m_folder,
            m_pipeline == Pipeline::Compute,
            m_defines,
            m_read
        );
        VKM_OPENGL_CHECK(program = glCreateProgram());
        checkProgram(program, startProgram(program, stages), m_name, m_read);
    } catch (const std::exception& error) {
        deleteName(Kind::Program, program);
        LOG_ERROR("Reload of '%s' failed, keeping the previous program: %s", m_name.c_str(), error.what());
        return false;
    }
    return take(program);
}

bool ShaderBase::dependsOn(const std::vector<std::string>& changed) const {
    const fs::path folder = canonicalPath(m_folder);
    for (const std::string& file : changed) {
        if (fs::path(file).parent_path() == folder) return true;
        if (std::find(m_read.begin(), m_read.end(), file) != m_read.end()) return true;
    }
    return false;
}

bool ShaderBase::take(GLuint program) {
    if (!adopt(program, m_name)) return false;
    deleteStages(std::exchange(m_stages, {}));
    m_uniformLocationCache.clear();
    m_uniformNames.clear();
    m_sent.clear();
    return true;
}

int32_t ShaderBase::uniformLocation(const char* name, IfAbsent ifAbsent) const {
    if (!VKM_GUARD(name != nullptr, "shader '%s' asked for a uniform by null", m_name.c_str())) return -1;
    if (!named(__func__)) return -1;
    finishLink();
    const auto it = m_uniformLocationCache.find(std::string_view(name));
    if (it != m_uniformLocationCache.end()) {
        return it->second;
    }

    int32_t location = -1;
    VKM_OPENGL_CHECK(location = glGetUniformLocation(id(), name));
    if (location == -1 && ifAbsent == IfAbsent::Warn) {
        LOG_WARNING("Shader '%s' uniform '%s' does not exist", m_name.c_str(), name);
    }

    const std::string& owned = m_uniformNames.emplace_back(name);
    m_uniformLocationCache.emplace(std::string_view(owned), location);
    return location;
}

bool ShaderBase::hasUniform(const char* name) const {
    return uniformLocation(name, IfAbsent::Quiet) != -1;
}

int32_t ShaderBase::locationToChange(const char* name, const void* value, uint32_t bytes) {
    const int32_t location = uniformLocation(name, IfAbsent::Warn);
    if (location < 0) return -1;
    const auto at = static_cast<size_t>(location);
    if (at >= m_sent.size()) m_sent.resize(at + 1);
    SentValue& sent = m_sent[at];
    if (sent.bytes == bytes && std::memcmp(sent.words.data(), value, bytes) == 0) return -1;
    std::memcpy(sent.words.data(), value, bytes);
    sent.bytes = bytes;
    return location;
}

void ShaderBase::setUniform4f(const char* uniformName, float f0, float f1, float f2, float f3) {
    const float values[]   = {f0, f1, f2, f3};
    const int32_t location = locationToChange(uniformName, &values, sizeof(values));
    if (location != -1) VKM_OPENGL_CHECK(glProgramUniform4f(id(), location, f0, f1, f2, f3));
}

void ShaderBase::setUniform3f(const char* uniformName, float f0, float f1, float f2) {
    const float values[]   = {f0, f1, f2};
    const int32_t location = locationToChange(uniformName, &values, sizeof(values));
    if (location != -1) VKM_OPENGL_CHECK(glProgramUniform3f(id(), location, f0, f1, f2));
}

void ShaderBase::setUniform2f(const char* uniformName, float f0, float f1) {
    const float values[]   = {f0, f1};
    const int32_t location = locationToChange(uniformName, &values, sizeof(values));
    if (location != -1) VKM_OPENGL_CHECK(glProgramUniform2f(id(), location, f0, f1));
}

void ShaderBase::setUniform1f(const char* uniformName, float f0) {
    const int32_t location = locationToChange(uniformName, &f0, sizeof(f0));
    if (location != -1) VKM_OPENGL_CHECK(glProgramUniform1f(id(), location, f0));
}

void ShaderBase::setUniform4fv(const char* uniformName, const glm::vec4& v) {
    const int32_t location = locationToChange(uniformName, &v, sizeof(v));
    if (location != -1) VKM_OPENGL_CHECK(glProgramUniform4fv(id(), location, 1, &v[0]));
}

void ShaderBase::setUniform3fv(const char* uniformName, const glm::vec3& v) {
    const int32_t location = locationToChange(uniformName, &v, sizeof(v));
    if (location != -1) VKM_OPENGL_CHECK(glProgramUniform3fv(id(), location, 1, &v[0]));
}

void ShaderBase::setUniform2i(const char* uniformName, int32_t i0, int32_t i1) {
    const int32_t values[] = {i0, i1};
    const int32_t location = locationToChange(uniformName, &values, sizeof(values));
    if (location != -1) VKM_OPENGL_CHECK(glProgramUniform2i(id(), location, i0, i1));
}

void ShaderBase::setUniform2fv(const char* uniformName, const glm::vec2& v) {
    const int32_t location = locationToChange(uniformName, &v, sizeof(v));
    if (location != -1) VKM_OPENGL_CHECK(glProgramUniform2fv(id(), location, 1, &v[0]));
}

void ShaderBase::setUniformMatrix4fv(const char* uniformName, const glm::mat4& matrix) {
    const int32_t location = locationToChange(uniformName, &matrix, sizeof(matrix));
    if (location == -1) return;
    VKM_OPENGL_CHECK(glProgramUniformMatrix4fv(id(), location, 1, GL_FALSE, &matrix[0][0]));
}

void ShaderBase::setUniformMatrix3fv(const char* uniformName, const glm::mat3& matrix) {
    const int32_t location = locationToChange(uniformName, &matrix, sizeof(matrix));
    if (location == -1) return;
    VKM_OPENGL_CHECK(glProgramUniformMatrix3fv(id(), location, 1, GL_FALSE, &matrix[0][0]));
}

void ShaderBase::setUniform1i(const char* uniformName, int32_t i0) {
    const int32_t location = locationToChange(uniformName, &i0, sizeof(i0));
    if (location != -1) VKM_OPENGL_CHECK(glProgramUniform1i(id(), location, i0));
}

void ShaderBase::setUniform3iv(const char* uniformName, const glm::ivec3& v) {
    const int32_t location = locationToChange(uniformName, &v, sizeof(v));
    if (location != -1) VKM_OPENGL_CHECK(glProgramUniform3iv(id(), location, 1, &v[0]));
}

} // namespace Vkm::OpenGL
