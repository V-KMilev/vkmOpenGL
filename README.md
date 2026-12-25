# vkmOpenGL

vkmOpenGL is the layer between a renderer and OpenGL. Everything that OpenGL makes, such as a texture, a buffer or a shader program, is a C++ object here, and the rest of what a renderer calls is a set of functions. The library loads OpenGL, skips the calls that would change nothing, and refuses a wrong argument with a reason.

It has six parts, and each is a folder under `vkm_opengl/`:

| Part                                  | What it gives a renderer                                                                          |
|---------------------------------------|---------------------------------------------------------------------------------------------------|
| [`core/`](#loading-and-drawing-state) | Loading OpenGL, the state a draw uses (depth test, blending, culling), limits and driver messages |
| [`shader/`](#shaders)                 | Programs built from folders of GLSL files, and rebuilt when a file changes                        |
| [`texture/`](#textures)               | Textures of every kind, and how a shader reads them                                               |
| [`buffer/`](#buffers-and-frames)      | GPU memory, the data of each frame, copies read back by the CPU, and the GPU's time               |
| [`vertex/`](#vertex-arrays-and-draws) | What a vertex is made of, and the draw calls                                                      |
| [`target/`](#framebuffers)            | The textures a pass draws into, or the window                                                     |

A frame goes through them like this:

```
CPU data   --> Block, StreamRing --> buffers  --+
image data --> Texture ------------> textures --+--> VertexArray::draw...() --> FrameBuffer --> the window
GLSL files --> Shader -------------> programs --+                                   |
                                                                                    +--> ReadbackBuffer --> the CPU
```

## A first draw

```cpp
using namespace Vkm::OpenGL;

const Loaded loaded = load(glfwGetProcAddress);  // a context is current; with EGL, pass eglGetProcAddress
if (!loaded.ok) {
    std::fprintf(stderr, "%s\n", loaded.reason.c_str());
    return;
}

setShaderSources({"shaders", "include", ""});    // programs under shaders/, shared includes in shaders/include/
Shader sky("sky", {"STARS"});                    // builds shaders/sky/, with STARS defined in each of its stages
Texture noise("noise", {GL_TEXTURE_2D, GL_RGBA8, 256, 256});  // its texels are undefined until noise.upload()
VertexArray screen("screen");

sky.bind();
noise.bindSlot(0);
screen.drawArrays(GL_TRIANGLES, 0, 3);           // the vertex stage makes the triangle from gl_VertexID
```

## The parts

The headers document every call, and [how it works](docs/how-it-works.md) explains what happens behind them.

### Loading and drawing state

`load()` finds OpenGL's functions for the context that is current. Call it before anything else in the library. It returns a `Loaded`, which says whether the context can be used, and if not, why.

The functions of `core/context.h` set how pixels are drawn: the depth test, blending, face culling, the scissor rectangle and more. The same header gives the driver's limits (`integer()`) and the memory barriers.

- **The library remembers most of what it bound and set.** Setting or binding again what it remembers makes no OpenGL call. If your own code makes `gl*` calls as well, read [what it remembers](docs/how-it-works.md#what-it-remembers) first: it says what your calls must put back.
- **Every object has a label,** the name that a GPU debugger shows for it. `enableGLDebugLogging()` writes the driver's own messages to the log.

More: [loading](docs/how-it-works.md#loading), [debug features](docs/how-it-works.md#debug-features).

### Shaders

A program is a folder of stages. A graphics program has a `vertex.shader` and a `fragment.shader`, and it may have a `geometry.shader`. A compute program has a `compute.shader`. `Shader` and `ComputeShader` build them.

`setShaderSources()` says where programs are read from, before the first one is made. It takes three things:

- **The root** is the folder that holds the programs' folders.
- **The include folder** holds files that many programs share. `#include "name.glsl"` copies a file into a stage. The file is looked for beside the file that includes it, and then in the include folder.
- **The prelude** is text that every stage starts with. It brings values from your C++ code into every shader.

A `Shader` can also be given a list of defines, so that one folder builds several variants of a program.

- **Parallel compiling:** after `compileInParallel()`, the driver compiles programs on threads of its own where it can. Each call of `startNextShader()` gives it one, and then each of `checkNextShader()` checks one, so that no frame waits for all of them. `shader/shader_builds.h` says in what order to call them.
- **Hot reload:** `reloadChangedShaders(lookAtShaderFiles())` rebuilds the programs whose files changed. The look makes no OpenGL call, so it can run on another thread. A program that no longer compiles keeps its last good build, and the error is logged.

More: [shaders](docs/how-it-works.md#shaders), [what the driver compiles](docs/how-it-works.md#what-the-driver-compiles). `shader/shader_sources.h` lists what a shader file may hold.

### Textures

A `Texture` is a 2D texture, an array, a 3D texture, a cube or a cube array. A `TextureShape` gives its kind, format, size and levels, and they never change.

- **Filling it:** `upload()` fills a whole level from memory. `uploadRegion()` fills a rectangle of one layer from a buffer, so that a large level can go up a piece at a time. Block-compressed textures have a call of each kind too.
- **Reading it:** a `Sampling` says how a shader reads a texture: its wrapping, its filters and its comparison. Each texture has one. A `Sampler` is bound beside a texture and takes the place of the texture's own, so one texture can be read in two ways at once.
- **`TextureView`** reads some of the levels of another texture, in the same format or another.
- **`MultisampleTexture`** holds several samples for each pixel. It can only be drawn into, and read one sample at a time.
- **`cubeFaceView()`** gives the view matrix for drawing into one face of a cube.

More: [objects](docs/how-it-works.md#objects).

### Buffers and frames

A `Buffer` is GPU memory of a fixed size. It has no kind of its own: each use says whether it is read as vertices, indices, draw commands or a block in a shader. A `BufferSpan` is a range of bytes in a buffer. Most calls that read a buffer take one.

The CPU writes the next frame while the GPU still draws the last ones. A frame that the GPU has not finished is **in flight**, and new data must not overwrite what it still reads. Three classes carry data to the GPU:

- **`StreamRing`** takes the data of each frame. Each frame in flight has a region of its own, a buffer. `endFrame()` ends the frame.
- **`DeviceStream`** is for frame data that many passes read. It copies what it is given into the GPU's own memory once, where reading is faster.
- **`Block<T>`** holds a struct that shaders read, and sends it only when it changed.

Four more let the CPU learn from the GPU without waiting for it:

- **`Fence`** marks a point in the commands, and says when the GPU has passed it.
- **`ReadbackBuffer`** copies a buffer, a texture or a framebuffer for the CPU to read. The copy arrives some frames later.
- **`TimerRing`** measures how long the GPU takes for a span, which is the commands between `start()` and `stop()`. The answer comes some frames later.
- **`GpuClock`** says when a time of the GPU's, such as a span's stop, was on the CPU's steady clock. Call `follow()` once a frame, before the frame's first command.

One more keeps memory where the GPU reads it fast:

- **`InUseRing`** copies a little from every texture and buffer in turn, each once a `ROUND`. A driver moves memory that the GPU left unused for minutes out of video memory, and the frame it does so in waits. Call `touch()` once a frame with the time since the last call.

More: [per-frame data](docs/how-it-works.md#per-frame-data), [GPU time](docs/how-it-works.md#gpu-time), [memory kept in place](docs/how-it-works.md#memory-kept-in-place).

### Vertex arrays and draws

A `VertexArray` describes what a vertex is made of, and draws.

- **An attribute** is one input of the vertex shader, such as a position. `setAttribute()` gives its format and the binding it reads from.
- **A binding** is a numbered slot that a buffer feeds. `setVertexBuffer()` says which bytes it reads, so one vertex array can read from a new place in each frame.

Every draw is a member of the array it draws from and binds that array itself: plain, indexed and instanced draws, and lists of draws in one call.

### Framebuffers

A `FrameBuffer` holds the textures that a pass draws into, its attachments. `bind()` makes the draws that follow go there. The framebuffer also clears its attachments (`clearColor()`, `clearDepth()`) and copies pixels to another one (`blit()`). A `FrameBuffer` made by default is the window's, which is used in the same way and takes no texture.

## Rules that hold everywhere

- **There is one context, and every call is made on its thread,** except `lookAtShaderFiles()`, which makes no OpenGL call. No assert checks the thread. A program that moves to another context first destroys every object while the old one is current, and then calls `load()` again. `load()` refuses the new context while an object of the old one lives.
- **An object owns what it holds in OpenGL,** from its constructor to its destructor. To change its size or format, assign it a new one. An object made by default is empty until a real one is assigned to it, but a `FrameBuffer` made by default is the window's. Only a program changes in place, when it is reloaded, so ask for its `id()` each time instead of keeping it.
- **`const` is about what an object holds on the GPU.** An upload, a clear, a copy into it or a uniform needs an object that is not `const`. A bind, a draw or a read does not.
- **A call that a header rules out is the caller's error.** It is asserted, with the reason. Where asserts are off, the call does nothing, logs the same reason as an error, and returns what its header says. A constructor that is refused makes an empty object.
- **A value that a header gives as an example ("e.g.") is OpenGL's own.** OpenGL takes or refuses it, and `VKM_OPENGL_CHECKS` shows its error.

## Adding it to a project

Add the repository as a submodule:

```
git submodule add https://github.com/V-KMilev/vkmOpenGL.git modules/vkmOpenGL
```

Then `add_subdirectory` it, after the two targets it needs and does not bring: `glm`, whose types its calls take, and `vkm_log` of [vkmLog](https://github.com/V-KMilev/vkmLog), which it logs through. The build stops and says so when one is missing. Link `vkm_opengl`, a shared library: on Windows, set `CMAKE_RUNTIME_OUTPUT_DIRECTORY` before you add it, so that its DLL lies beside your program, where Windows looks for it. Include headers by the library's folder, and find everything in `Vkm::OpenGL`:

```cpp
#include "vkm_opengl/texture/texture.h"
```

**The context is yours to make.** The library links no window library and no OpenGL library. Make a context current, through a window or through EGL, and give `load()` the lookup that comes with it. `vkm_opengl/core/gl.h` then gives OpenGL's own names to your code too.

**Requirements:** C++17 and CMake 3.28, with GCC 15.2 or Clang 21.1.8, the versions that CI builds with (`ci/toolchain.json`). The compiler must run as `g++` or `clang++`; clang-cl is refused. It builds on Linux and on Windows. The driver must offer the core profile of the OpenGL that `vkm_opengl/core/version.h` states.

| Option                   | Default | What                                                                                                                                                                      |
|--------------------------|---------|---------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| `VKM_OPENGL_CHECKS`      | `OFF`   | Asks OpenGL for an error after every call, and stops the program on one. Each call then waits for the driver. It may be a generator expression, such as `$<CONFIG:Debug>` |
| `VKM_OPENGL_BUILD_TESTS` | `OFF`   | Builds the library's suite ([Tests](#tests))                                                                                                                              |

Asserts follow vkmLog's switch, `VKM_LOG_ASSERTS`, or the build type when that is not set.

**The loader it brings:** `modules/glad` is the output of [glad](https://github.com/Dav1dde/glad), kept as it was generated. Its header, `modules/glad/include/glad/gl.h`, opens with the version and extensions it loads and the command line that made it. Its license is on its SPDX line, `(WTFPL OR CC0-1.0) AND Apache-2.0`, where the Apache part is the Khronos registry's. `modules/glad/LICENSE` is the one that glad ships for its generator and the registry.

## Headers

Each header is under `vkm_opengl/`. The library's own headers are under `vkm_opengl/detail/`, and no program includes them.

| Header                          | What                                                                                                                   |
|---------------------------------|------------------------------------------------------------------------------------------------------------------------|
| `core/load.h`                   | `load`, `Loaded`                                                                                                       |
| `core/gl.h`                     | OpenGL's own names, for your code                                                                                      |
| `core/version.h`                | `OPENGL_MAJOR`, `OPENGL_MINOR`, `GLSL_VERSION`: the OpenGL that the library needs                                      |
| `core/context.h`                | The drawing state, `integer`, `versionString`, `rendererString`, `memoryBarrier`, `flush`                              |
| `core/debug.h`                  | `enableGLDebugLogging`                                                                                                 |
| `core/object.h`                 | `Object`, the base of every class that owns an OpenGL object                                                           |
| `shader/shader_sources.h`       | `setShaderSources`, `ShaderSources`, and what a shader file may hold                                                   |
| `shader/shader.h`               | `Shader`                                                                                                               |
| `shader/compute_shader.h`       | `ComputeShader`                                                                                                        |
| `shader/shader_base.h`          | `ShaderBase`: what the two share, which is the uniforms                                                                |
| `shader/shader_builds.h`        | `compileInParallel`, `countShaders`, `startNextShader`, `checkNextShader`, `lookAtShaderFiles`, `reloadChangedShaders` |
| `texture/texture.h`             | `Texture`, `TextureShape`, `TextureRegion`, `mipCount`                                                                 |
| `texture/multisample_texture.h` | `MultisampleTexture`                                                                                                   |
| `texture/texture_view.h`        | `TextureView`                                                                                                          |
| `texture/sampling.h`            | `Sampling`, `maxSupportedAnisotropy`                                                                                   |
| `texture/sampler.h`             | `Sampler`                                                                                                              |
| `texture/cube_faces.h`          | `cubeFaceView`                                                                                                         |
| `buffer/buffer.h`               | `Buffer`, `BufferSpan`, `bindRange`, `MOST_OFFSET_ALIGNMENT`, `grownTo`                                                |
| `buffer/block.h`                | `Block`                                                                                                                |
| `buffer/stream_ring.h`          | `StreamRing`, `DeviceStream`                                                                                           |
| `buffer/fence.h`                | `Fence`                                                                                                                |
| `buffer/readback_buffer.h`      | `ReadbackBuffer`                                                                                                       |
| `buffer/timer_ring.h`           | `TimerRing`                                                                                                            |
| `buffer/gpu_clock.h`            | `GpuClock`                                                                                                             |
| `buffer/in_use_ring.h`          | `InUseRing`                                                                                                            |
| `vertex/vertex_array.h`         | `VertexArray`, `AttributeKind`, `DrawElementsIndirectCommand`                                                          |
| `target/frame_buffer.h`         | `FrameBuffer`                                                                                                          |

## Tests

`VKM_OPENGL_BUILD_TESTS` builds the library's suite, in `tests/`. It uses [vkmTest](https://github.com/V-KMilev/vkmTest), so add its target `vkm_test` before the library. Each test is a `TEST("what works")`. It becomes a CTest named `vkm_opengl: <what works>` and runs in a process of its own. In a project that calls `enable_testing()`, run them with `ctest -L vkm_opengl`, and add `-C <config>` under a multi-config generator. Beside them, CTests check the library as a consumer builds it: its includes, its CMake and its checks.

The tests in `tests/gpu/` need an OpenGL context. They make it through EGL, so they need a GPU but no display, and they have the label `gpu` as well. On a machine without a device they are skipped and say why. Set `VKM_GPU_REQUIRED=1` where a device must be there, and they fail instead.

## License

vkmOpenGL is source-available under the [vkmEngine License](LICENSE), the engine's own, which holds for each vkm library used alone. [CONTRIBUTING.md](CONTRIBUTING.md) says how a change is shared.
