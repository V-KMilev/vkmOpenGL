#include "gpu/context.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>

#include <cstring>
#include <vector>

#include "vkm_opengl/core/gl.h"
#include "vkm_opengl/core/load.h"
#include "vkm_opengl/core/version.h"

#include "vkm_test/scratch.h"

namespace Vkm::OpenGLTest {

namespace {

// Made current and loaded; or, made with KHR_no_error, made current alone, for a test of what load() says of it.
std::string makeContext(bool noError = false) {
    const auto queryDevices = reinterpret_cast<PFNEGLQUERYDEVICESEXTPROC>(
        eglGetProcAddress("eglQueryDevicesEXT")
    );
    const auto platformDisplay = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(
        eglGetProcAddress("eglGetPlatformDisplayEXT")
    );
    if (!queryDevices || !platformDisplay) return "EGL_EXT_platform_device is not available";

    // Every device, not the first: a software rasterizer listed beside the GPU may give no core context.
    EGLint count = 0;
    if (!queryDevices(0, nullptr, &count) || count <= 0) return "EGL reports no devices";
    std::vector<EGLDeviceEXT> devices(static_cast<size_t>(count));
    if (!queryDevices(count, devices.data(), &count) || count <= 0) return "EGL reports no devices";

    std::string why = "no EGL device gives an OpenGL " + std::to_string(OpenGL::OPENGL_MAJOR) + "."
        + std::to_string(OpenGL::OPENGL_MINOR) + " core context";
    for (EGLint i = 0; i < count; ++i) {
        const EGLDisplay display = platformDisplay(EGL_PLATFORM_DEVICE_EXT, devices[i], nullptr);
        EGLint major = 0;
        EGLint minor = 0;
        if (display == EGL_NO_DISPLAY || !eglInitialize(display, &major, &minor)) continue;
        const char* extensions = eglQueryString(display, EGL_EXTENSIONS);
        const bool  checksNone = extensions && std::strstr(extensions, "EGL_KHR_create_context_no_error");
        if (!eglBindAPI(EGL_OPENGL_API) || (noError && !checksNone)) {
            eglTerminate(display);
            continue;
        }
        // The no-error attribute last: a display without its extension refuses it, so the others end the list there.
        const EGLint attributes[] = {
            EGL_CONTEXT_MAJOR_VERSION,       OpenGL::OPENGL_MAJOR,
            EGL_CONTEXT_MINOR_VERSION,       OpenGL::OPENGL_MINOR,
            EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
            noError ? EGL_CONTEXT_OPENGL_NO_ERROR_KHR : EGL_NONE, EGL_TRUE,
            EGL_NONE,
        };
        const EGLContext context = eglCreateContext(display, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, attributes);
        if (context == EGL_NO_CONTEXT) {
            eglTerminate(display);
            continue;
        }
        if (!eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context)) {
            eglDestroyContext(display, context);
            eglTerminate(display);
            continue;
        }
        if (noError) return {};
        const OpenGL::Loaded loaded = OpenGL::load(eglGetProcAddress);
        if (loaded.ok) return {};
        why = loaded.reason;
        eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        eglDestroyContext(display, context);
        eglTerminate(display);
    }
    return why;
}

[[noreturn]] void missing(const std::string& why) {
    Vkm::Test::missingDevice("VKM_GPU_REQUIRED", why);
}

} // namespace

void requireChildContext(const std::function<void()>& make) {
    if (Vkm::Test::inChild(make) != Vkm::Test::Ended::Returned) missing("no context a child can make");
}

void requireContext() {
    // The process's one context, kept until it ends: each test runs in a process of its own.
    static const std::string s_missing = makeContext();
    if (!s_missing.empty()) missing(s_missing);
}

void requireNewContext() {
    requireContext();
    const EGLDisplay display = eglGetCurrentDisplay();
    const EGLContext old     = eglGetCurrentContext();
    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(display, old);
    const std::string why = makeContext();
    if (!why.empty()) missing(why);
}

void requireNoErrorContext() {
    requireContext();
    const EGLDisplay display = eglGetCurrentDisplay();
    const EGLContext old     = eglGetCurrentContext();
    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(display, old);
    const std::string why = makeContext(true);
    if (!why.empty()) missing("no EGL device gives a context made with KHR_no_error");
}

void dropContext() {
    eglMakeCurrent(eglGetCurrentDisplay(), EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
}

void requireDefaultFramebuffer(int width, int height) {
    requireContext();
    const EGLDisplay display = eglGetCurrentDisplay();
    const EGLint config[] = {
        EGL_SURFACE_TYPE,    EGL_PBUFFER_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
        EGL_RED_SIZE,        8,
        EGL_GREEN_SIZE,      8,
        EGL_BLUE_SIZE,       8,
        EGL_ALPHA_SIZE,      8,
        EGL_NONE,
    };
    EGLConfig chosen = nullptr;
    EGLint    count  = 0;
    if (!eglChooseConfig(display, config, &chosen, 1, &count) || count == 0) {
        missing("the EGL device has no RGBA8 pbuffer config");
    }
    const EGLint size[] = {EGL_WIDTH, width, EGL_HEIGHT, height, EGL_NONE};
    const EGLSurface surface = eglCreatePbufferSurface(display, chosen, size);
    if (surface == EGL_NO_SURFACE) missing("the EGL device makes no pbuffer");
    if (!eglMakeCurrent(display, surface, surface, eglGetCurrentContext())) {
        missing("the context cannot be made current with a pbuffer");
    }
    // First made current with no surface, a context may draw to and read from no buffer until told; one the driver names is kept, as a single-buffered pbuffer has no back buffer.
    GLint draw = GL_NONE;
    GLint read = GL_NONE;
    glGetIntegerv(GL_DRAW_BUFFER, &draw);
    glGetIntegerv(GL_READ_BUFFER, &read);
    if (draw == GL_NONE) glDrawBuffer(GL_BACK);
    if (read == GL_NONE) glReadBuffer(GL_BACK);
}

} // namespace Vkm::OpenGLTest
