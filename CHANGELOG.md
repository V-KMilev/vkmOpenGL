# Changelog

Notable changes to vkmOpenGL, newest first. Each release is tagged `vX.Y.Z`.

## 2.0.0

vkmGL is vkmOpenGL: renamed for its subject, cut to what a renderer calls, loading OpenGL itself, remembering what it binds and sets, and refusing what its headers rule out. Every consumer changes its target, includes and names. It takes in the unreleased 1.1.2 to 1.1.5.

- **Breaking**:
  - **Renamed:** the repository, the target `vkm_opengl`, the namespace `Vkm::OpenGL`, `VKM_OPENGL_CHECK`, `VKM_OPENGL_CHECKS`; `GLObject` is `Object` and `GLBuffer` is `Buffer`. Headers are named from the repository's root, `#include "vkm_opengl/<part>/<file>.h"`, without the `gl_` prefix; internals are in `vkm_opengl/detail/`.
  - **glew is gone:** a glad loader for OpenGL 4.5 core is committed, so nothing is fetched or linked; `load(lookup)` takes the context's own lookup (`glfwGetProcAddress`, `eglGetProcAddress`). The consumer provides glm and vkm_log; `GLM_ENABLE_EXPERIMENTAL` is no longer set for it. Asserts follow vkmLog's `VKM_LOG_ASSERTS`.
  - **`Context` is gone:** the pipeline state is set by free functions in `core/context.h`, through one record of what GL holds, which `load()` starts anew; `setDefaultState(depthFunc, cullFace)`, `memoryBarrier()`. Its clears are a framebuffer's. `integer()` takes only the names its header lists (the limits a host checks as it starts, and `GL_VIEWPORT`); `maxSamples()` and `maxTextureSize()` are gone: ask `integer(GL_MAX_COLOR_TEXTURE_SAMPLES)`, `integer(GL_MAX_DEPTH_TEXTURE_SAMPLES)` (a format's own bound is its `GL_SAMPLES`) or `integer(GL_MAX_TEXTURE_SIZE)`.
  - **`load()` refuses** a context older than `OPENGL_MAJOR.OPENGL_MINOR` (4.5), one made with `KHR_no_error`, and any while names of the last context are held, saying why; it packs pixel rows tight (`setPixelAlignment` is gone).
  - **`Object` owns its name:** a subclass hands it over by `adopt()`, which labels it; it is deleted with the object. `isValid()` and `setLabel()` are gone.
  - **One `Buffer`** in place of the buffer classes; their maps and `IndexBuffer` are gone. `Block<T>` sends a struct, or its prefix, only when it changed. `copyFrom` and `setVertexBuffer` take a `BufferSpan`; `bindRange(target, binding, span)` is free, for storage and uniform buffers.
  - **One `Texture`** for 2D, 2D array, 3D, cube and cube array, made whole by its constructor, with `MultisampleTexture` and a public `TextureView`, in place of `Texture2D`, `Texture2DArray`, `Texture3D`, `TextureCube`, `TextureCubeArray` and `MipChainTexture`; `RenderBuffer` is gone. One `Sampling`, in GL's own values (`GL_REPEAT`, `GL_LINEAR`, a compare or `GL_NONE`), for a texture, a view and a `Sampler`. `setSwizzle` takes an array.
  - **The window is a `FrameBuffer` made by default:** it binds, clears, blits and is captured as any other; `bindDefault`, `unbind()` and `readDefault` are gone. `attachTexture()` is `attach()`, taking a `Texture` or a `MultisampleTexture`, and `attachLayer()` a `Texture`; `blit()` takes two framebuffers; `bind()` takes no target; `checkStatus` is gone; `clearColorUnsigned` clears an unsigned buffer.
  - **`ReadbackBuffer::capture(Buffer)`** copies from the start, taking no offset.
  - **A draw binds its own array:** `VertexArray::bind()` and `unbind()`, `addBuffer` and `VertexBufferLayout` are gone. `multiDrawElementsIndirect(mode, commands)` reads the span's commands, its count gone.
  - **A program is a folder** under the root `setShaderSources()` gives, with an include folder and a prelude: `Shader(folder, defines)`, `ComputeShader(folder)`. `Shader(GraphicsShaderSource)`, the moves, `checkShaders`, `unbind`, `getName`, `getPath`, `setUniform1ui`, `zeroUniforms` and `finish` are gone; `registerShader` and its kin are no longer public.
  - **`const` is what an object holds on the GPU:** an upload, a clear, a copy into it or a uniform needs it not `const`.
  - **Counts, sizes and indices are unsigned** in every call; a base vertex and positions stay signed. `OPENGL_MAJOR` and `OPENGL_MINOR` state the OpenGL needed.
  - **A call given what its header rules out does nothing:** an assert, saying why, and with the library's asserts off the same words logged as an error.
- **New**:
  - **A compile error names the line in its own file:** each `#include` is inlined in a guard and every file numbered by `#line`; a file holding what a driver would read otherwise is refused, naming its line.
  - **A variant is a list of defines** (1.1.5), declared in every stage after the prelude.
  - **`reloadChangedShaders()`** rebuilds only the programs that read a file written, added or removed, keeping the last on a failure.
  - **What the library remembers goes no further when a call changes nothing** (1.1.2): the program in use, the vertex array and what feeds it, each texture unit, the draw-indirect buffer, the framebuffer bound and its buffers, the pipeline state, and each uniform's value.
  - **`ReadbackBuffer`** captures any framebuffer, fenced, and `wait()` lands a capture for a host closing.
  - **`Texture::copyFrom`** copies layers of another texture with no framebuffer between them (1.1.3); an array's anisotropy is set where it stands.
  - **`VertexArray`, `Sampler` and `ReadbackBuffer`** can be made empty.
  - **`cube_faces.h`** gives OpenGL's cube-face order with each face's view; **`DrawElementsIndirectCommand`** is the record an indirect draw reads.
- **Fixed**:
  - **Programs compile on one of the driver's threads** (1.1.4): with every thread it offered, one driver corrupted the heap, and at two one of its threads read freed memory.
  - **A texture unit whose texture is deleted** takes the next bind.
  - **A stream's write and patch** cannot wrap past 32 bits.
  - **A label longer than the driver takes** is cut to its tail, where a path's file name is.
  - **A NaN degree of anisotropy**, which crashed one driver, is refused.
  - **An include chain nested past `MOST_NESTED_INCLUDES`** (256 files below its stage, as deep as C++'s preprocessor takes) is refused at its line, where it ran the stack out.
  - **The error check** logs each GL error code once, so a queue that never empties, as with no context current on Windows, ends it.
- **Build**:
  - **The build needs CMake 3.28**, newer than 1.1.1 asked for.
  - **CI** builds the library alone, C++17, with the compiler, CMake and Ninja the engine pins (GCC 15.2 or Clang 21.1.8, CMake 3.28): GCC and Clang on Linux and on Windows, each with its asserts and checks on, and off as a consumer's release build has them; it runs the GPU suite on Mesa, and a version tag publishes its CHANGELOG section.
  - **The suite** runs on vkmTest, its GPU tests through EGL with no window.

## 1.1.1

A host checks its programs one at a time, so no frame waits on them all.

- **`checkNextShader()`** checks one program the driver is done with: on some drivers asking for a link status is where the program is really built, so `checkShaders()` was one long frozen frame. `ShaderBase::checked()` says whether a program has been checked, and `countShaders()` counts those that have not (`ShaderCount::unchecked`).

## 1.1.0

What a renderer reached past vkmGL for, now in it: parallel shader builds, array and multisampled textures, fences and readbacks, and the state a frame sets.

- **Parallel shader builds**: `ShaderBase::compileInParallel` hands each program to the driver's own threads and checks it at its first use; `ready()` asks without waiting, `countShaders()` counts the live shaders and how many are still compiling, for a progress bar, and `checkShaders()` checks every one, so a broken program is found before anything binds it.
- **`zeroUniforms`** sets every plain uniform of a program to zero, so a pass sharing it starts from nothing another pass left.
- **`Texture2DArray`**: layers of one size and format, sampled whole or through a view in another format, bound as a layered image, cleared a level at a time, its levels built from the first. `Texture2D` can be multisampled, binds a level as an image and clears a level; `TextureCubeArray` copies one cube over another.
- **`Fence`** owns a sync object, and `StreamRing` waits on them; a **`ReadbackBuffer`** is a persistently mapped copy the CPU reads once it has landed, never waiting. `GLBuffer` copies, clears and reads back by name.
- **`VertexArray`** sets attribute formats of each kind, its buffer bindings and index buffer, and draws instanced, multi and indirect.
- **`Context`** caches alpha to coverage, polygon offset, depth clamp, clip planes and a per-buffer color mask, and sets clip control, pixel alignment and seamless cubes; `setDefaultState` resets them all. `FrameBuffer` clears its own attachments by name.
- The driver's debug messages log under the category `DRIVER`, and its performance notes below high severity at debug rather than as warnings.
- `BufferSpan` and `bindRange` live in `gl_buffer.h`, beside the buffer they name.
- vkm_gl requires only the `glm` and `vkm_log` targets; the consumer makes the context and starts glew. Its tests build when the consumer sets `VKM_GL_BUILD_TESTS`.

Fixes: a shader moved into place is in the registry, so hot reload and `countShaders()` find it, and the moved-from one is not walked; the framebuffer status check goes through `VKM_GL_CHECK`.

## 1.0.0

The first release with a changelog. vkmGL needs OpenGL 4.5 core and edits every object through direct state access, so nothing it does disturbs what is bound.

- **Direct state access throughout.** Buffers, textures, framebuffers, render buffers, vertex arrays and samplers are made with `glCreate*` and edited by name; uniforms are set with `glProgramUniform*`, on a program whether it is bound or not.
- **Immutable texture storage.** A `Texture2D` allocates `Texture2DParams::levels` levels at creation (`levelCount`: the whole chain with `generateMipmaps`, else one); `uploadLevel`, `uploadCompressedLevel`, `generateMipmaps` and `setSwizzle` fill and shape them, and `setData` makes new storage only for a new size, keeping the swizzle. A texture of no size has none and samples black.
- **`StreamRing`**: per-frame data written straight into a persistently mapped buffer, three regions fenced in turn, so the CPU never writes what the GPU still reads nor waits on the frame it is building. `BufferSpan` and `bindRange` carry where a write went.
- **`DeviceStream`**: per-frame data the GPU reads many times a frame, written through the ring and copied once into a buffer in the GPU's own memory; `patch` rewrites a range of it and leaves the rest, so data that barely changes is not sent whole again, and `resize` changes its length, keeping what it holds.
- `FrameBuffer::attachTexture` and `attachLayer` replace `attachTexture2D` and the cube textures' `attachFace`; `FrameBuffer::blit` names its source and target.
- `Context::clear` takes the value depth clears to, for a reversed depth buffer.
- The GLSL version injected when none is set is 450.

Breaking: `Texture2D` and `Texture3D` lose `bind()`/`unbind()` and `bindSlot` its target; `TextureCube::create` loses its transfer format and type; `Texture3D::download` takes the destination's size; `VertexArray::setAttributeDivisor` is `setDivisor`, taking the buffer's start index; `Texture2D::setData` keeps the internal format the texture was made with rather than inferring one from its pixel format; `Texture2D::setSwizzle` is no longer const; `FrameBufferDimension` and `FrameBufferAttachment` are gone.

## Before 1.0.0

Tags v0.0.3 to v0.1.0 (August to October 2026) carry no changelog: the OpenGL 4.3 wrappers the engine was built on - buffers, textures, framebuffers, shaders with a shared prelude and hot reload, debug output - grown and renumbered with the engine (see its history for what each one changed).
