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
 * @brief A program built from a folder of shader stages, with its uniforms set by name.
 *
 * The constructor compiles, links and checks it. Once compileInParallel() has answered true, the check is left to checkNextShader() or to the first use: a bind, a dispatch, a setter or hasUniform(), which throws when it fails.
 *
 * A program whose arguments the constructor refused is empty. Do not use it.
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
         * Call it after each load(), before the programs are made. Where it answers true, a new program is checked at its first use, which waits for the driver, or by checkNextShader().
         *
         * @return Whether the driver now compiles in parallel. False when it has no parallel_shader_compile extension, and a program is then still checked as it is built.
         */
        static bool compileInParallel();

        // Each sets this program's uniform, whether the program is bound or not. A name must not be null. One the program lacks is logged once.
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
         * @brief Whether the program has an active uniform called @p name. Unlike a setter, it logs nothing when there is none.
         *
         * @param name Never null.
         * @return Whether it is active. With the library's asserts off, false for null and for an empty program.
         */
        bool hasUniform(const char* name) const;

    protected:
        /// Which stages a program's folder holds.
        enum class Pipeline {
            Graphics,  ///< vertex.shader, fragment.shader, and geometry.shader where the folder has one.
            Compute    ///< compute.shader.
        };

        /**
         * @brief Build the program from the stages in @p folder, with @p defines declared in each.
         *
         * @param folder   Under the root that setShaderSources() gave.
         * @param defines  As Shader's constructor takes them.
         * @param pipeline Which stages the folder holds.
         * @throws std::runtime_error As the constructors of Shader and ComputeShader say.
         */
        ShaderBase(const std::string& folder, std::vector<std::string> defines, Pipeline pipeline);

        /**
         * @brief Use this program for the draws that follow.
         *
         * @throws std::runtime_error When this first use finds that a stage does not compile or the program does not link. The message says why.
         */
        void bind() const;

    private:
        using UniformLocations = std::unordered_map<std::string_view, int32_t>;  ///< By name. The key is a view, so that looking up a string literal allocates nothing.

        /// What a setter last sent to a location.
        struct SentValue {
            std::array<uint32_t, 16> words{};    ///< Room for a mat4.
            uint32_t                 bytes = 0;  ///< How many bytes of words are set. 0 when the value is not known, as after a link.
        };

        /// Whether to warn of a name that the program lacks.
        enum class IfAbsent {
            Quiet,
            Warn
        };

        friend ShaderCount countShaders();
        friend bool checkNextShader();
        friend uint32_t reloadChangedShaders();

        /// Whether the driver has finished the compile and the link, failed or not. It does not wait.
        bool ready() const;

        /// Whether the compile and the link were checked.
        bool checked() const { return m_stages.empty(); }

        /**
         * @brief Wait for the compile and the link, check them, and free the stages. It does nothing once the program is checked.
         *
         * @throws std::runtime_error When a stage does not compile or the program does not link. The message says why. The program stays, unusable.
         */
        void finishLink() const;

        /**
         * @brief Build the program again from its folder.
         *
         * @return Whether the new program took the old one's place. When it did not, the log says why.
         */
        bool tryRecompile();

        /**
         * @brief Whether the last build read one of @p changed, or one lies in the program's folder. It may be a stage the program lacked, or an include that is now found first.
         *
         * @param changed The files written, added or removed since the last poll, as canonical paths.
         */
        bool dependsOn(const std::vector<std::string>& changed) const;

        /**
         * @brief The location of the uniform @p name, looked up once and kept.
         *
         * @param name     A copy is kept in m_uniformNames.
         * @param ifAbsent Whether to warn when the program lacks the name.
         * @return The location, or -1 when the program has no such active uniform.
         */
        int32_t uniformLocation(const char* name, IfAbsent ifAbsent) const;

        /**
         * @brief Find where to send a uniform's value, unless the program holds that value already.
         *
         * @param name  The uniform's name.
         * @param value The value a setter is about to send.
         * @param bytes The size of @p value, at most a mat4's.
         * @return The location, now remembered as holding @p value. -1 when the program lacks the uniform, or when nothing changed.
         */
        int32_t locationToChange(const char* name, const void* value, uint32_t bytes);

        /**
         * @brief Take @p program in place of the last one, and forget what was remembered of its uniforms.
         *
         * @param program The GL name of a program just made.
         * @return Whether it was taken. With the library's asserts off, false for 0, and the last program is kept.
         */
        [[nodiscard]] bool take(GLuint program);

    private:
        std::string              m_folder;  ///< Under the root.
        std::vector<std::string> m_defines;
        Pipeline                 m_pipeline = Pipeline::Graphics;
        std::string              m_name;    ///< The program's label: the folder's name, then each define after a '+'.
        std::vector<std::string> m_read;    ///< Every file that the last build read, failed or not, once each and canonical. Their order gives the file numbers in a compile error.

        mutable std::deque<std::string> m_uniformNames;  ///< The text behind the cache's keys. A deque's elements keep their addresses as it grows.

        mutable UniformLocations m_uniformLocationCache;

        std::vector<SentValue> m_sent;  ///< What each location holds, by location.

        mutable std::vector<GLuint> m_stages;  ///< Empty once the program is checked.
};

} // namespace Vkm::OpenGL
