#pragma once

// A stand-in for a driver, which answers as load() needs it to, with no context.

#include <cstring>

#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/load.h"

namespace Vkm::OpenGLTest {

inline const char* g_version = "4.5.0 stand-in";  ///< What the stand-in answers for GL_VERSION.

inline const GLubyte* GLAPIENTRY standInString(GLenum name) {
    return reinterpret_cast<const GLubyte*>(name == GL_VERSION ? g_version : "");
}
inline const GLubyte* GLAPIENTRY standInStringi(GLenum, GLuint) {
    return reinterpret_cast<const GLubyte*>("");
}
inline void GLAPIENTRY standInIntegerv(GLenum name, GLint* value) {
    *value = name == GL_MAX_LABEL_LENGTH ? 256 : 0;
}
inline void GLAPIENTRY standInQueryiv(GLenum, GLenum, GLint* value) {
    *value = 0;
}
inline GLenum GLAPIENTRY standInError() {
    return GL_NO_ERROR;
}

/// For any function that only sets something.
template <typename... Values>
void GLAPIENTRY standInSet(Values...) {}

/// A stand-in as a lookup hands it out.
template <typename Function>
Vkm::OpenGL::GLFunction standIn(Function* function) {
    return reinterpret_cast<Vkm::OpenGL::GLFunction>(function);
}

/**
 * @brief The lookup for load().
 *
 * Null for a function that load() does not call.
 */
inline Vkm::OpenGL::GLFunction standInLookup(const char* name) {
    if (std::strcmp(name, "glGetString") == 0)       return standIn(standInString);
    if (std::strcmp(name, "glGetStringi") == 0)      return standIn(standInStringi);
    if (std::strcmp(name, "glGetIntegerv") == 0)     return standIn(standInIntegerv);
    if (std::strcmp(name, "glGetQueryiv") == 0)      return standIn(standInQueryiv);
    if (std::strcmp(name, "glGetError") == 0)        return standIn(standInError);
    if (std::strcmp(name, "glDisable") == 0)         return standIn(standInSet<GLenum>);
    if (std::strcmp(name, "glColorMask") == 0)       return standIn(standInSet<GLboolean, GLboolean, GLboolean, GLboolean>);
    if (std::strcmp(name, "glDepthMask") == 0)       return standIn(standInSet<GLboolean>);
    if (std::strcmp(name, "glDepthFunc") == 0)       return standIn(standInSet<GLenum>);
    if (std::strcmp(name, "glCullFace") == 0)        return standIn(standInSet<GLenum>);
    if (std::strcmp(name, "glFrontFace") == 0)       return standIn(standInSet<GLenum>);
    if (std::strcmp(name, "glBlendFunc") == 0)       return standIn(standInSet<GLenum, GLenum>);
    if (std::strcmp(name, "glPolygonMode") == 0)     return standIn(standInSet<GLenum, GLenum>);
    if (std::strcmp(name, "glPolygonOffset") == 0)   return standIn(standInSet<GLfloat, GLfloat>);
    if (std::strcmp(name, "glBindVertexArray") == 0) return standIn(standInSet<GLuint>);
    if (std::strcmp(name, "glUseProgram") == 0)      return standIn(standInSet<GLuint>);
    if (std::strcmp(name, "glBindFramebuffer") == 0) return standIn(standInSet<GLenum, GLuint>);
    if (std::strcmp(name, "glBindBuffer") == 0)      return standIn(standInSet<GLenum, GLuint>);
    if (std::strcmp(name, "glPixelStorei") == 0)     return standIn(standInSet<GLenum, GLint>);
    return nullptr;
}

} // namespace Vkm::OpenGLTest
