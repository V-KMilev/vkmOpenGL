# Changelog

Notable changes to vkmOpenGL, newest first. Each release is tagged `vX.Y.Z`.

## 2.0.0

vkmGL is now vkmOpenGL. It is smaller, it loads OpenGL itself, it skips the calls that would change nothing, and it refuses a wrong call with a reason. Nearly every name changed, so a program that used 1.1.1 has work to do. The first part goes through it in the order of a program, and what is new and what is fixed comes after. Versions 1.1.2 to 1.1.5 were never released, and this one holds them.

### What you must change

**Your project**

- **Take the library from its new address,** https://github.com/V-KMilev/vkmOpenGL. Link `vkm_opengl` instead of `vkm_gl`, and write `Vkm::OpenGL` instead of `Vkm::GL`. `VKM_GL_BUILD_TESTS` is `VKM_OPENGL_BUILD_TESTS`.
- **Include headers by folder:** `"gl_texture.h"` is `"vkm_opengl/texture/texture.h"`. The README lists every header.
- **Build with CMake 3.28** and GCC 15.2 or Clang 21.1.8. Other kinds of compiler are refused.
- **Drop glew.** The library brings its own loader, downloads nothing and links no OpenGL library. Where your own code calls OpenGL, include `vkm_opengl/core/gl.h`. The library no longer defines `GLM_ENABLE_EXPERIMENTAL`, so define it yourself if you use such a part of glm.
- **Read the [license](LICENSE).** The library now comes with one, the vkmEngine License.

**Starting**

- **Call `load()` instead of `glewInit()`,** with the lookup of whatever made your context, such as `load(glfwGetProcAddress)`. The `Loaded` it returns says whether the context can be used, and if not, why. It refuses a context older than OpenGL 4.5, one made with `KHR_no_error`, and a new one while an object of the last one lives.
- **Turn the error checks on where you want them.** 1.1.1 checked every call for an OpenGL error in a debug build. Now the CMake option `VKM_OPENGL_CHECKS` does, and it is off by default. `VKM_GL_CHECK` and `checkGLError` are no longer yours to use.
- **Expect the driver's messages later than the call that caused them.** `enableGLDebugLogging()` takes no argument and no longer makes the driver wait.

**Drawing state.** The class `Context` is gone, and its calls are free functions in `core/context.h`.

| In 1.1.1                                                    | Now                                                                                                      |
|-------------------------------------------------------------|----------------------------------------------------------------------------------------------------------|
| `setDefaultState()`                                         | `setDefaultState(GL_LEQUAL, GL_BACK)`                                                                    |
| `setClearColor()`, `clearColor()`, `clear()`                | `clearColor()` and `clearDepth()` of a `FrameBuffer`                                                     |
| `enableScissor()`, `setPolygonMode(face, mode)`             | `setScissorTest()`, `setPolygonMode(mode)`                                                               |
| `maxTextureSize()`, `maxSamples()`                          | `integer()` with `GL_MAX_TEXTURE_SIZE`, `GL_MAX_COLOR_TEXTURE_SAMPLES` or `GL_MAX_DEPTH_TEXTURE_SAMPLES` |
| `integer()` with any name                                   | `integer()` with the few names that its header lists                                                     |
| `finish()`                                                  | a `Fence`: `place()`, then `wait()`                                                                      |
| `setPixelAlignment()`                                       | gone: rows of pixels are always tightly packed                                                           |
| The stencil test, `setBlendEquation()`, `setClipDistance()` | gone: call OpenGL yourself                                                                               |
| What was last set, such as `getDepthFunc()`                 | gone, except `frontFace()`                                                                               |

**Every object.** `GLObject` is `Object`, and `getID()` is `id()`. The constructor of a texture, a buffer, a sampler, a vertex array or a framebuffer takes a label first, the name that a GPU debugger shows, in place of `setLabel()`. `getName()` and `getPath()` are gone. An object made without arguments is empty, and its `id()` is 0, which takes the place of `isValid()`.

**Textures.** One class, `Texture`, takes the place of five. A `TextureShape` gives its kind, format, size and levels. A `Sampling` says how it is read, in OpenGL's own values, such as `GL_REPEAT` for `TextureWrap::Repeat`.

| In 1.1.1                                                                      | Now                                                                      |
|-------------------------------------------------------------------------------|--------------------------------------------------------------------------|
| `Texture2D`, `Texture2DArray`, `Texture3D`, `TextureCube`, `TextureCubeArray` | `Texture(label, shape, sampling)`                                        |
| `Texture2DParams` and its kind, `renderTargetParams()`                        | a `TextureShape` and a `Sampling`                                        |
| `MipChainTexture`, `Texture2DArrayParams::viewFormat`                         | a `Texture`, and a `TextureView` for each other way it is read           |
| `Texture2DParams::samples`, `RenderBuffer`                                    | a `MultisampleTexture`, or a plain `Texture`                             |
| `uploadLevel()`, `uploadCompressedLevel()`, `setData()`                       | `upload()`, `uploadCompressed()`; for another size, assign a new texture |
| `setWrap()`, `setFilter()`, `setMaxAnisotropy()`                              | `setSampling()`                                                          |
| `Sampler::Params`, `setParams()`                                              | a `Sampling` for the constructor; to change it, assign a new `Sampler`   |
| `Sampler::unbindSlot(slot)`                                                   | `Sampler().bindSlot(slot)`                                               |
| `getWidth()`, `getHeight()`, `levels()`, `getParams()`                        | `width(level)`, `height(level)`, `shape()`, `sampling()`                 |
| `levelCount()`, `copyCube()`                                                  | `mipCount()`, `copyFrom()`                                               |
| `Texture3D::download()`                                                       | `ReadbackBuffer::capture()`, one layer at a time                         |

- **Upload the pixels after you make the texture, and ask for mipmaps.** A `Texture2D` took its pixels when it was made, and made its mipmaps and read them unless told otherwise. A `Texture` takes no pixels and has one level unless its shape says more. `upload()` fills a level, `generateMipmaps()` fills the smaller ones, and a `Sampling` reads level 0 until its `minFilter` names a mipmap filter.
- **Ask for repeating.** A `Sampler` repeated a texture by default. A `Sampling` clamps it to the edge.

**Buffers.** One class, `Buffer`, takes the place of `GLBuffer` and the vertex, index, uniform and storage buffers. Its size never changes. It has no kind and no usage hint, because each use says how it is read.

| In 1.1.1                                            | Now                                                                                           |
|-----------------------------------------------------|-----------------------------------------------------------------------------------------------|
| `allocate()`, `getSize()`                           | assign a new `Buffer`; `size()`                                                               |
| `bindBase(point)`, `bindRange(point, offset, size)` | `bindRange(target, point, span)`, a free function, with `span()` or `span(offset, bytes)`     |
| `bind()`, `unbind()`, `getTarget()`                 | gone: each use is given its buffer                                                            |
| `copyFrom(source, sourceOffset, offset, bytes)`     | `copyFrom(source.span(sourceOffset, bytes), offset)`                                          |
| `map()`, `mapRange()`                               | `update()`, or a `StreamRing` for what changes each frame                                     |
| `uploadIfChanged()`, `uploadPrefixIfChanged()`      | `send()` and `sendPrefix()` of a `Block<T>`                                                   |
| `ReadbackBuffer::capture(source, offset)`           | `capture(source)`, from the start of the source                                               |
| `StreamRing::FRAMES`, `StreamRing::regionBytes()`   | `FRAMES_IN_FLIGHT`; `fits(bytes)`, which says whether a write goes in without a larger buffer |
| `StreamRing()` with 1 MiB a region                  | the first write sizes the ring; give a size to allocate nothing while the program runs        |
| `DeviceStream::resize(bytes)`                       | `resize(ring, bytes)`                                                                         |
| `DeviceStream()`                                    | `DeviceStream(label)`                                                                         |

**Vertex arrays and draws.** A draw binds its own vertex array, so `bind()` and `unbind()` are gone.

- **Describe a vertex with `setAttribute()` and feed it with `setVertexBuffer()`,** which takes a span of a buffer. `VertexBufferLayout` and `addBuffer()` are gone.
- **Draw indices through the vertex array,** with `drawElementsBaseVertex()` for `IndexBuffer::draw()` and `multiDrawElementsIndirect()` for `drawInstanced()`. Indices are 32-bit. `multiDrawElementsIndirect()` takes no count: it draws every `DrawElementsIndirectCommand` in its span.

**Framebuffers.** A `FrameBuffer` made without arguments is now the window's, and `FrameBuffer(label)` makes a new one.

| In 1.1.1                                              | Now                                                                                 |
|-------------------------------------------------------|-------------------------------------------------------------------------------------|
| `bindDefault()`, `unbind()`                           | `bind()` of the window's `FrameBuffer`                                              |
| `bind(target)`, `checkStatus()`                       | `bind()`; `isComplete()`, which logs the reason                                     |
| `readDefault()`                                       | `ReadbackBuffer::capture()` of the window's `FrameBuffer`                           |
| `attachTexture()`, `attachLayer()`, `blit()` with ids | `attach()`, `attachLayer()`, `blit()` with the textures and framebuffers themselves |
| `attachRenderBuffer()`                                | `attach()` with a `Texture` or a `MultisampleTexture`                               |
| `clearColor()` with an array                          | `clearColor()` with a `glm::vec4`, `clearColorUnsigned()` with a `glm::uvec4`       |

**Shaders.** A program is still a folder of stages, now under one root.

| In 1.1.1                                          | Now                                                                             |
|---------------------------------------------------|---------------------------------------------------------------------------------|
| `setShaderPrelude(version, text)`                 | `setShaderSources({root, includes, prelude})`, before the first program is made |
| `Shader(GraphicsShaderSource)`                    | `Shader(folder, defines)`: one folder, and a list of defines for each variant   |
| `ComputeShaderSource`, `preprocessShaderSource()` | gone: a program is made from its folder                                         |
| `reloadChangedShaders(folder)`, `tryRecompile()`  | `reloadChangedShaders()`, which watches the root                                |
| `checkShaders()`, `ready()`, `checked()`          | `checkNextShader()`, one program in each call, and `countShaders()`             |
| `ComputeShader::bind()`                           | gone: `dispatch()` binds the program                                            |
| `setUniform1ui()`                                 | an `int` uniform, or a value in a `Block`                                       |
| `zeroUniforms()`                                  | gone: a pass sets every uniform that it reads                                   |
| `unbind()`, `compileInParallel(false)`            | gone                                                                            |
| Moving a `Shader`                                 | gone: hold it in a `std::unique_ptr`                                            |

- **A missing include now fails the program.** 1.1.1 logged it and went on. `shader/shader_sources.h` lists what else a shader file may not hold.

**Everywhere**

- **Counts, sizes and indices are unsigned.** Positions and a base vertex stay signed.
- **An object that you change may not be `const`.** An upload, a clear, a copy into it and a uniform are changes; a bind, a draw and a read are not.
- **Put back what your own OpenGL calls change.** The library now also remembers the program, the vertex array, the framebuffer, the texture in each unit and the value of each uniform. [What it remembers](docs/how-it-works.md#what-it-remembers) has the whole list.
- **A call that a header rules out is asserted, with the reason.** Where asserts are off, it does nothing and logs an error. Asserts follow vkmLog's `VKM_LOG_ASSERTS`.

### New

- **Shaders:** a compile error names the file and the line, also inside an include. After a change, only the programs that read the changed file are rebuilt.
- **Textures:** `uploadRegion()` and `uploadCompressedRegion()` fill a rectangle of a level from a buffer, so that a large texture can go up a piece at a time. `copyFrom()` copies layers between two textures of one kind, format and size. `cubeFaceView()` gives the view for drawing into one face of a cube.
- **Copies for the CPU:** a `ReadbackBuffer` also captures a texture or a framebuffer, and `wait()` is for a program that closes before its last copy has come.
- **GPU time:** a `TimerRing` measures how long the GPU takes for a part of a frame, and answers some frames later without waiting. `slots()` says how many parts it can hold, which is 0 where the driver has no timer.
- **Data of each frame:** `StreamRing::retire()` deletes a buffer once no frame reads it. Every `endFrame()` now counts, also after a frame that wrote nothing, so you can count `FRAMES_IN_FLIGHT` frames for objects of your own, from a frame that wrote to the ring. `DeviceStream::reserve()` makes room ahead. The ring and a `DeviceStream` grow by half as much again, the rule of `grownTo()`, which also says how large to make a buffer of your own that has become too small.

### Fixed

- **Parallel compiling:** with all the threads that it offered, one driver corrupted memory. `compileInParallel()` now asks for one thread.
- **A long label** is cut to its end, where a path has its file name. The driver refused it before.
- **A stream** refuses a size that does not fit in 32 bits, which wrapped round before.
- **An anisotropy that is not a number** is refused. It crashed one driver.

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
