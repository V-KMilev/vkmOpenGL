#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/object.h"
#include "vkm_opengl/shader/shader_reload.h"

namespace Vkm::OpenGL {

/**
 * @brief A program built from a folder of stages, its uniforms set by name: what Shader and ComputeShader share.
 *
 * Its stages are compiled and linked as it is made, and checked then; once compileInParallel() has asked for a thread of the driver's own, they are built there and checked at the program's first use or by checkNextShader(). That first use, by bind(), a setter or hasUniform(), may then throw, as bind() says. Hot reload rebuilds it (shader_reload.h). One refused as it is made holds no program, and is not reloaded: it is not to be bound, dispatched or asked for a uniform.
 */
class ShaderBase : public Object {
    public:
        ~ShaderBase() override;

        ShaderBase(const ShaderBase& other) = delete;
        ShaderBase& operator=(const ShaderBase& other) = delete;

        ShaderBase(ShaderBase && other) = delete;
        ShaderBase& operator=(ShaderBase && other) = delete;

        /**
         * @brief Let the driver compile and link programs on a thread of its own, if it can.
         *
         * Called once a context is loaded, and again for each context load() loads after, before the programs it should speed. A program built after it is handed to the driver and checked at its first use, which waits for it. Before it, or on a driver without GL_KHR_parallel_shader_compile or GL_ARB_parallel_shader_compile, a program is checked as it is built.
         *
         * @return Whether the driver now compiles in parallel.
         */
        static bool compileInParallel();

        // Uniform setters, on this program whether it is bound or not. A name, never null, is looked up once, from any string; the value a setter last sent a location is not sent again (docs/how-it-works.md, "What it remembers").
        void setUniform4f(const char* uniformName, float f0, float f1, float f2, float f3);
        void setUniform3f(const char* uniformName, float f0, float f1, float f2);
        void setUniform2f(const char* uniformName, float f0, float f1);
        void setUniform1f(const char* uniformName, float f0);

        void setUniform4fv(const char* uniformName, const glm::vec4& v);
        void setUniform3fv(const char* uniformName, const glm::vec3& v);
        void setUniform2fv(const char* uniformName, const glm::vec2& v);

        void setUniformMatrix4fv(const char* uniformName, const glm::mat4& matrix);
        void setUniformMatrix3fv(const char* uniformName, const glm::mat3& matrix);

        void setUniform1i(const char* uniformName, int32_t i0);
        void setUniform2i(const char* uniformName, int32_t i0, int32_t i1);
        void setUniform3iv(const char* uniformName, const glm::ivec3& v);

        /**
         * @brief Whether the program has @p name as an active uniform, asked without a warning when it has not.
         *
         * A setter warns, once, of a name the program lacks; a variant of a program may leave a feature's uniforms out, and a caller that expects that asks first.
         *
         * @param name The uniform's name; never null.
         * @return Whether it is active; with the library's asserts off, false for null, or for no program.
         */
        bool hasUniform(const char* name) const;

    protected:
        /// The pipeline a program runs in: which stages its folder holds.
        enum class Pipeline {
            Graphics,  ///< vertex.shader and fragment.shader, and geometry.shader where it is there.
            Compute    ///< compute.shader.
        };

        /**
         * @brief Build the program from @p folder's stages, each with @p defines declared.
         *
         * @param folder   The folder of stages, under the root setShaderSources() gave (shader_sources.h).
         * @param defines  The program's defines, as Shader says; its label names them after the folder's name.
         * @param pipeline Which stages the folder holds.
         * @throws std::runtime_error As Shader's and ComputeShader's constructors say.
         */
        ShaderBase(const std::string& folder, std::vector<std::string> defines, Pipeline pipeline);

        /**
         * @brief Use this program for the draws that follow, unless it is in use already.
         *
         * @throws std::runtime_error When checked now, at its first use, and a stage failed to compile or the program to link, saying why.
         */
        void bind() const;

    private:
        using UniformLocations = std::unordered_map<std::string_view, int32_t>;  ///< Name to location, keyed by view: a literal is found unallocated.

        /// What a setter last sent a location: a driver call is far dearer than comparing the bytes.
        struct SentValue {
            std::array<uint32_t, 16> words{};    ///< Room for a mat4.
            uint32_t                 bytes = 0;  ///< 0 is not known, as after a link.
        };

        /// Whether a name a program lacks is said, the first time it is looked up.
        enum class IfAbsent {
            Quiet,  ///< hasUniform(): an absent uniform is expected.
            Warn    ///< A setter: an absent uniform is a mistake, or a variant's.
        };

        friend ShaderCount countShaders();
        friend bool checkNextShader();
        friend uint32_t reloadChangedShaders();

        /// Whether the driver is done compiling and linking it, failed or not, asked without waiting.
        bool ready() const;

        /// Whether nothing is left to check: its compile and link checked, by finishLink() or a reload.
        bool checked() const { return m_stages.empty(); }

        /**
         * @brief Wait for the program's compile and link, check them, and free its stages.
         *
         * Nothing once checked. A failure frees the stages and throws; the program stays, unusable, for its owner to drop.
         *
         * @throws std::runtime_error When a stage failed to compile or the program to link, saying why.
         */
        void finishLink() const;

        /**
         * @brief Build the program again from its folder, keeping the one it has unless the new one links.
         *
         * @return Whether the new program linked and took the old one's place; why not is logged.
         */
        bool tryRecompile();

        /**
         * @brief Whether a reload rebuilds it for @p changed: one is a file its last build read, or lies in its folder, where a file added may be a stage it lacked or an include read before the include folder's.
         *
         * @param changed Files written, added or removed since the last poll, each canonical.
         */
        bool dependsOn(const std::vector<std::string>& changed) const;

        /**
         * @brief The location of @p name, looked up once and kept.
         *
         * @param name     The uniform's name, kept in m_uniformNames so the cache's key outlives it.
         * @param ifAbsent Whether a name the program lacks is said.
         * @return The location; -1 when the program has no such active uniform.
         */
        int32_t uniformLocation(const char* name, IfAbsent ifAbsent) const;

        /**
         * @brief Where to send @p bytes of @p value for @p name, unless its location holds them already.
         *
         * @param name  The uniform's name.
         * @param value What a setter is about to send.
         * @param bytes Its size, at most a mat4's.
         * @return The location, now holding @p value; -1 when there is none or nothing changed.
         */
        int32_t locationToChange(const char* name, const void* value, uint32_t bytes);

        /**
         * @brief Make @p program this one's, in place of the last, whose stages not yet checked go with it.
         *
         * @param program Just made.
         * @return Whether it is this one's: with the library's asserts off, false for 0, the last kept.
         */
        [[nodiscard]] bool take(GLuint program);

    private:
        std::string              m_folder;   ///< The folder of stages, under the root.
        std::vector<std::string> m_defines;  ///< Declared in every stage, as a reload declares them again.
        Pipeline                 m_pipeline = Pipeline::Graphics;
        std::string              m_name;     ///< Its label: the folder's name and each define after a '+'.
        std::vector<std::string> m_read;     ///< Each file its last build read, failed or not, once each and canonical: what a reload watches, and what a compile error's file numbers name.

        mutable std::deque<std::string> m_uniformNames;  ///< Backs the cache keys; a deque's addresses stay put as it grows.

        mutable UniformLocations m_uniformLocationCache;  ///< Each uniform's location once asked; its keys are m_uniformNames'.

        std::vector<SentValue> m_sent;  ///< By location: what each holds, as setters know.

        mutable std::vector<GLuint> m_stages;  ///< The stages of a program not yet checked: checked() says when none are left.
};

} // namespace Vkm::OpenGL
