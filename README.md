# vkmOpenGL

OpenGL objects and state for a renderer that makes no `gl*` call of its own. Every GL object - program, texture, buffer, vertex array, framebuffer, sampler, fence - is a class here, edited by name through direct state access; pipeline state goes through the functions of `core/context.h`; every call after `load()` is under `VKM_OPENGL_CHECK`.

## Conventions

- **One context, from one thread.** Every call is the context's thread's, and nothing is called before `load()` answers that the current context is the version `core/version.h` states; a context made after it is loaded again once every object made in the one before is destroyed, while that one was current: `load()` answers no while one lives, as its name in the next may be another's.
- **Every GL object is a class that owns its name** (`core/object.h`), made whole by its constructor and labeled for a GPU debugger. To remake one, assign it a new one; one made by default is none, or the window's for a `FrameBuffer`, but for a program, which its folder makes. A program alone is made anew in place, by a reload, so a caller asks for its name rather than keeping it. A `Fence` is made in use: each `place()` makes its sync object, and one that has passed lets it go.
- **`const` is what an object holds on the GPU.** A write to it - an upload, a clear, a copy into it, a uniform - needs it not `const`; a bind, a draw or a read does not.
- **A bind or a set of what the library remembers goes no further when it changes nothing;** any other reaches GL each time. `docs/how-it-works.md`, "What it remembers", lists what the library remembers between calls, and what a consumer's own `gl*` calls must leave as they found it.
- **A program is a folder** of stages under the root `setShaderSources()` gives - `vertex.shader`, `fragment.shader` and an optional `geometry.shader`, or a `compute.shader` - each read with the prelude and the program's defines before it; `#include "name.glsl"` inlines a file from beside the including file or else from the include folder, in a conditional group too, and a stage compiles the first copy its groups take of a file that keeps the rules `ShaderSources` gives.
- **A call given what its header rules out does nothing.** It guards each such value with vkmLog's `VKM_GUARD`: an assert, saying why, and with the library's asserts off the same words logged as an error, after which it returns: a constructor makes an object holding no name, as one made by default does, and a call that answers gives the none its header names. Values a header names by example ("e.g.") are GL's own, which GL takes or refuses: an error `VKM_OPENGL_CHECKS` stops at.

## A draw

```cpp
using namespace Vkm::OpenGL;

const Loaded loaded = load(glfwGetProcAddress);  // a context is current: its window's lookup, or eglGetProcAddress
if (!loaded.ok) {
    std::fprintf(stderr, "%s\n", loaded.reason.c_str());
    return;
}

setShaderSources({"shaders", "include", ""});    // programs under shaders/, shared includes in shaders/include/
Shader sky("sky", {"STARS"});                    // STARS is defined in each of the folder's stages
Texture noise("noise", {GL_TEXTURE_2D, GL_RGBA8, 256, 256});
VertexArray screen("screen");

sky.bind();
noise.bindSlot(0);
screen.drawArrays(GL_TRIANGLES, 0, 3);           // the vertex stage makes the triangle from gl_VertexID
```

`docs/how-it-works.md` gives the reasons behind what the headers state.

## Requirements

C++17, GCC 15.2 or Clang 21.1.8, CMake 3.28: the versions CI builds with, from `ci/toolchain.json`; through `g++` or `clang++` (clang-cl is refused), on Linux or on Windows. A driver of the OpenGL that `vkm_opengl/core/version.h` states, `OPENGL_MAJOR`.`OPENGL_MINOR` core.

## Use

Add it as a submodule and `add_subdirectory` it. It links glm and `vkm_log`, and no OpenGL library: the consuming project adds the `glm` and `vkm_log` targets first, as it uses them itself, and the build stops with the reason when one is missing. It vendors only its loader, `modules/glad`: glad's output, generated once and kept as generated (its header, `modules/glad/include/glad/gl.h`, opens with the version and extensions it loads and the command line that made it; its license is its SPDX line, (WTFPL OR CC0-1.0) AND Apache-2.0, the Apache part the Khronos registry's; `modules/glad/LICENSE` is the one glad ships, for the generator and the registry), so nothing is fetched. It needs no window library: the consumer makes a context current, from a window or from EGL, and calls `Vkm::OpenGL::load()` with that window's lookup of OpenGL's functions before the first call; it answers whether OpenGL loaded and why not. `vkm_opengl/core/gl.h` gives OpenGL's own names to a consumer's code, loaded by that call.

```
git submodule add https://github.com/V-KMilev/vkmOpenGL.git modules/vkmOpenGL
```

The library is `vkm_opengl`, shared. Headers are included by the library's folder: `#include "vkm_opengl/texture/texture.h"`; everything is in `Vkm::OpenGL`.

| Option                   | Default | What                                                                                                                                                                                 |
|--------------------------|---------|--------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| `VKM_OPENGL_CHECKS`      | `OFF`   | `VKM_OPENGL_CHECK` reads GL's error queue after every call, and stops the program on an error: a stall per call. A generator expression decides per configuration: `$<CONFIG:Debug>` |
| `VKM_OPENGL_BUILD_TESTS` | `OFF`   | Builds the suite, as Tests below says                                                                                                                                                |

A consumer that leaves `VKM_OPENGL_CHECKS` off gets no checks. Its asserts follow vkmLog's one switch, `VKM_LOG_ASSERTS`, and otherwise the build type.

## What it holds

| Folder    | What                                                                                                                                                           |
|-----------|----------------------------------------------------------------------------------------------------------------------------------------------------------------|
| `core`    | `load()`, OpenGL's names (`gl.h`), pipeline state and limits (`context.h`), `memoryBarrier`, `Object`, debug output, the version it needs                      |
| `buffer`  | `Buffer`, `BufferSpan` and `bindRange`; `Block`, a struct sent only when it changed; `StreamRing`, `DeviceStream`, `Fence`, `ReadbackBuffer`                   |
| `vertex`  | `VertexArray` (attribute formats, bindings, draws)                                                                                                             |
| `texture` | `Texture` (2D, array, 3D, cube, cube array), `MultisampleTexture`, `TextureView`, `Sampling`, `Sampler`; each cube face's view, in GL's order (`cubeFaceView`) |
| `target`  | `FrameBuffer`, or the window's, made by default                                                                                                                |
| `shader`  | `Shader`, `ComputeShader`, where programs are read from and the prelude every stage starts with (`shader_sources.h`), parallel compiling, hot reload           |

Each folder is under `vkm_opengl/`; the library's own headers are under `vkm_opengl/detail/`, which no consumer includes.

## Tests

`tests/` holds the library's own suite, on [vkmTest](https://github.com/V-KMilev/vkmTest): built with `VKM_OPENGL_BUILD_TESTS` once the consumer has added vkmTest's target `vkm_test`, it runs in the consumer's tree with `ctest -L vkm_opengl`, and `-C <config>` under a multi-config generator. What needs a context is labeled `gpu` as well, and is skipped, saying why, on a machine with no device, or fails where `VKM_GPU_REQUIRED=1`. `tests/CMakeLists.txt` says how the suite is laid out.

## License

vkmOpenGL is source-available under the [vkmEngine License](LICENSE), the engine's own, which holds for each vkm library used alone. [CONTRIBUTING.md](CONTRIBUTING.md) says how a change is shared.
