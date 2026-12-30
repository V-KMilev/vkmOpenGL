# Changelog

Notable changes to vkmOpenGL, newest first. Each release is tagged `vX.Y.Z`.

## 2.1.0

- **Whether the graphics card is full.** `ranOutOfMemory` says whether the driver has run out of memory since you last asked. A program that ships asks OpenGL for no errors, so a full card left things missing or black without a word. Ask it once a world has loaded, not in every frame.

## 2.0.0

vkmGL is now vkmOpenGL. It is smaller, it loads OpenGL itself, it skips the calls that would change nothing, and it refuses a wrong call with a reason. Nearly every name changed, so a program that used 1.1.1 has work to do, and this list goes through it in the order of a program. Versions 1.1.2 to 1.1.5 were never released, and this one holds them. The [README](README.md) has a first draw, and [how it works](docs/how-it-works.md) explains the reasons.

- **Your project**:
  - The library's new address is https://github.com/V-KMilev/vkmOpenGL. Link `vkm_opengl` instead of `vkm_gl`, and write `Vkm::OpenGL` instead of `Vkm::GL`. `VKM_GL_BUILD_TESTS` is `VKM_OPENGL_BUILD_TESTS`.
  - Headers are included by folder: `"gl_texture.h"` is `"vkm_opengl/texture/texture.h"`. The README lists every header.
  - The build takes CMake 3.28 and GCC 15.2 or Clang 21.1.8. Other kinds of compiler are refused.
  - glew is gone. The library brings its own loader, downloads nothing and links no OpenGL library. Where your own code calls OpenGL, include `vkm_opengl/core/gl.h`.
  - The library no longer defines `GLM_ENABLE_EXPERIMENTAL`. Define it yourself if you use such a part of glm.
  - The library now comes with a [license](LICENSE), the vkmEngine License.
- **Starting**:
  - `load()` takes the place of `glewInit()`. Give it the lookup of whatever made your context, such as `load(glfwGetProcAddress)`. The `Loaded` it returns says whether the context can be used, and if not, why.
  - `load()` refuses a context older than OpenGL 4.5, one made with `KHR_no_error`, and a new one while an object of the last one lives.
  - `load()` sets everything that the library remembers to OpenGL's initial values, so the context may have been drawn in before. The viewport is not part of that, and stays as it was.
  - The CMake option `VKM_OPENGL_CHECKS` turns the error checks on, and it is off by default. 1.1.1 checked every call for an OpenGL error in a debug build. `VKM_GL_CHECK` and `checkGLError` are no longer yours to use.
  - `enableGLDebugLogging()` takes no argument and no longer makes the driver wait, so a message may come later than the call that caused it.
- **Drawing state**: the class `Context` is gone, and its calls are free functions in `core/context.h`.
  - `setDefaultState()` is `setDefaultState(GL_LEQUAL, GL_BACK)`.
  - `setClearColor()`, `clearColor()` and `clear()` are `clearColor()` and `clearDepth()` of a `FrameBuffer`.
  - `enableScissor()` is `setScissorTest()`, and `setPolygonMode(face, mode)` is `setPolygonMode(mode)`.
  - `integer()` takes only the names that its header lists, among them how many storage blocks each stage and a whole program may read. `maxTextureSize()` is `integer(GL_MAX_TEXTURE_SIZE)`, and `maxSamples()` is `integer()` with `GL_MAX_COLOR_TEXTURE_SAMPLES` or `GL_MAX_DEPTH_TEXTURE_SAMPLES`.
  - `finish()` is a `Fence`: `place()`, then `wait()`.
  - `flush()` sends the commands issued so far to the GPU at once, and does not wait for them.
  - `setPixelAlignment()` is gone, because rows of pixels are always tightly packed.
  - The stencil test, `setBlendEquation()` and `setClipDistance()` are gone. Call OpenGL yourself.
  - What was last set, such as `getDepthFunc()`, can no longer be asked for, except `frontFace()`.
- **Every object**:
  - `GLObject` is `Object`, and `getID()` is `id()`. `getName()` and `getPath()` are gone.
  - The constructor of a texture, a buffer, a sampler, a vertex array or a framebuffer takes a label first, the name that a GPU debugger shows, in place of `setLabel()`.
  - An object made without arguments is empty, and its `id()` is 0, which takes the place of `isValid()`.
- **Textures**: one class, `Texture`, takes the place of five. A `TextureShape` gives its kind, format, size and levels. A `Sampling` says how it is read, in OpenGL's own values, such as `GL_REPEAT` for `TextureWrap::Repeat`.
  - `Texture2D`, `Texture2DArray`, `Texture3D`, `TextureCube` and `TextureCubeArray` are `Texture(label, shape, sampling)`.
  - `Texture2DParams` and its kind, and `renderTargetParams()`, are a `TextureShape` and a `Sampling`.
  - `MipChainTexture` and `Texture2DArrayParams::viewFormat` are a `Texture`, and a `TextureView` for each other way it is read.
  - `Texture2DParams::samples` and `RenderBuffer` are a `MultisampleTexture`, or a plain `Texture`.
  - `uploadLevel()`, `uploadCompressedLevel()` and `setData()` are `upload()` and `uploadCompressed()`. For another size, assign a new texture.
  - `setWrap()`, `setFilter()` and `setMaxAnisotropy()` are `setSampling()`.
  - `Sampler::Params` and its `setParams()` are a `Sampling` for the constructor. To change it, assign a new `Sampler`. `Sampler::unbindSlot(slot)` is `Sampler().bindSlot(slot)`.
  - `getWidth()`, `getHeight()`, `levels()` and `getParams()` are `width(level)`, `height(level)`, `shape()` and `sampling()`.
  - `levelCount()` is `mipCount()`, and `copyCube()` is `copyFrom()`, which copies layers between two textures of one kind, format and size.
  - `Texture3D::download()` is `ReadbackBuffer::capture()`, one layer at a time.
  - A `Texture` takes no pixels when it is made, and has one level unless its shape says more. `upload()` fills a level, `generateMipmaps()` fills the smaller ones, and a `Sampling` reads level 0 until its `minFilter` names a mipmap filter. A `Texture2D` took its pixels when it was made, and made its mipmaps and read them unless told otherwise.
  - A `Sampling` clamps a texture to its edge. A `Sampler` repeated it by default, so ask for repeating.
  - `uploadRegion()` and `uploadCompressedRegion()` fill a rectangle of a level from a buffer, so that a large texture can go up a piece at a time.
  - `cubeFaceView()` gives the view for drawing into one face of a cube.
- **Buffers**: one class, `Buffer`, takes the place of `GLBuffer` and the vertex, index, uniform and storage buffers. Its size never changes. It has no kind and no usage hint, because each use says how it is read.
  - `allocate()` is a new `Buffer`, assigned, and `getSize()` is `size()`.
  - `bindBase(point)` and `bindRange(point, offset, size)` are `bindRange(target, point, span)`, a free function, with `span()` or `span(offset, bytes)`. The offset must be a multiple of `MOST_OFFSET_ALIGNMENT`, 256 bytes, even where your driver asks for less, so that a range that binds on your machine binds on every other.
  - `bind()`, `unbind()` and `getTarget()` are gone, because each use is given its buffer.
  - `copyFrom(source, sourceOffset, offset, bytes)` is `copyFrom(source.span(sourceOffset, bytes), offset)`.
  - `map()` and `mapRange()` are `update()`, or a `StreamRing` for what changes each frame.
  - `uploadIfChanged()` and `uploadPrefixIfChanged()` are `send()` and `sendPrefix()` of a `Block<T>`.
  - `ReadbackBuffer::capture(source, offset)` is `capture(source)`, from the start of the source.
- **The data of each frame**:
  - `StreamRing::FRAMES` is `FRAMES_IN_FLIGHT`. `StreamRing::regionBytes()` is `fits(bytes)`, which says whether a write goes in without a larger buffer.
  - `StreamRing()` took 1 MiB a region. Now the first write sizes the ring and makes its buffers.
  - A ring that grows moves one region to a larger buffer in each frame, so no frame pays for all of them.
  - `StreamRing::reserve()` gives the regions room ahead, and `sized()` says when the last region has it, for a program that must allocate nothing while it runs. `roomFor()` says how much several writes need, and `fits()` takes its answer as it is, however large.
  - `StreamRing::retire()` deletes a buffer once no frame reads it.
  - Every `endFrame()` counts, also after a frame that wrote nothing, so you can count `FRAMES_IN_FLIGHT` frames for objects of your own, from a frame that wrote to the ring.
  - `DeviceStream()` is `DeviceStream(label)`, and its `resize(bytes)` is `resize(ring, bytes)`. Its `reserve()` makes room ahead.
  - The ring and a `DeviceStream` grow by half as much again, the rule of `grownTo()`, which also says how large to make a buffer of your own that has become too small.
- **Copies for the CPU**: a `ReadbackBuffer` also captures a texture or a framebuffer, and `wait()` is for a program that closes before its last copy has come.
- **GPU time**:
  - A `TimerRing` measures how long the GPU takes for a part of a frame, and answers some frames later without waiting. `slots()` says how many parts it can hold, which is 0 where the driver has no timer.
  - A `GpuClock` says when a time of the GPU's, such as the end of a `TimerRing`'s part, was on the CPU's steady clock. Call its `follow()` once a frame.
- **Memory kept in place**: an `InUseRing` copies a little from every living texture and buffer in turn, each once an `InUseRing::ROUND`, so that no driver moves them out of video memory for going unused and makes a frame wait while it does. Call its `touch()` once a frame.
- **Vertex arrays and draws**: a draw binds its own vertex array, so `bind()` and `unbind()` are gone.
  - `setAttribute()` describes a vertex and `setVertexBuffer()` feeds it from a span of a buffer. `VertexBufferLayout` and `addBuffer()` are gone.
  - `IndexBuffer::draw()` is `drawElementsBaseVertex()` of the vertex array, and `drawInstanced()` is `multiDrawElementsIndirect()`. Indices are 32-bit.
  - `multiDrawElementsIndirect()` takes no count: it draws every `DrawElementsIndirectCommand` in its span.
- **Framebuffers**: a `FrameBuffer` made without arguments is now the window's, and `FrameBuffer(label)` makes a new one.
  - `bindDefault()` and `unbind()` are `bind()` of the window's `FrameBuffer`, and `bind(target)` is `bind()`.
  - `checkStatus()` is `isComplete()`, which logs the reason.
  - `readDefault()` is `ReadbackBuffer::capture()` of the window's `FrameBuffer`.
  - `attachTexture()`, `attachLayer()` and `blit()` with ids are `attach()`, `attachLayer()` and `blit()` with the textures and framebuffers themselves. `attachRenderBuffer()` is `attach()` with a `Texture` or a `MultisampleTexture`.
  - `clearColor()` with an array is `clearColor()` with a `glm::vec4`, or `clearColorUnsigned()` with a `glm::uvec4`.
- **Shaders**: a program is still a folder of stages, now under one root.
  - `setShaderPrelude(version, text)` is `setShaderSources({root, includes, prelude})`, before the first program is made.
  - `Shader(GraphicsShaderSource)` is `Shader(folder, defines)`: one folder, and a list of defines for each variant.
  - `ComputeShaderSource` and `preprocessShaderSource()` are gone, because a program is made from its folder.
  - `reloadChangedShaders(folder)` and `tryRecompile()` are `reloadChangedShaders(lookAtShaderFiles())`, which rebuilds only the programs that read a file that changed. The look asks the disk about every file under the root. It makes no OpenGL call, so it can run on another thread.
  - `checkShaders()`, `ready()` and `checked()` are `checkNextShader()`, one program in each call, and `countShaders()`.
  - `ShaderBase::compileInParallel()` is `compileInParallel()`. After it, the driver has a new program only once `startNextShader()` gives it one, or at the program's first use, which waits for all that compile. `shader/shader_builds.h` says in what order to call them.
  - `ComputeShader::bind()` is gone, because `dispatch()` binds the program.
  - A vector uniform is set from a glm vector alone. `setUniform4f()`, `setUniform3f()` and `setUniform2f()` are `setUniform4fv()`, `setUniform3fv()` and `setUniform2fv()`, and `setUniform2i()` is `setUniform2iv()`.
  - `setUniform1ui()` is an `int` uniform, or a value in a `Block`. `zeroUniforms()` is gone: a pass sets every uniform that it reads.
  - `unbind()` and `compileInParallel(false)` are gone. A `Shader` is no longer moved: hold it in a `std::unique_ptr`.
  - A missing include fails the program. 1.1.1 logged it and went on. `shader/shader_sources.h` lists what else a shader file may not hold.
  - A compile error names the file and the line, also inside an include.
- **Everywhere**:
  - Counts, sizes and indices are unsigned. Positions and a base vertex stay signed.
  - An object that you change may not be `const`. An upload, a clear, a copy into it and a uniform are changes; a bind, a draw and a read are not.
  - Put back what your own OpenGL calls change. The library now also remembers the program, the vertex array, the framebuffer, the texture in each unit and the value of each uniform. [What it remembers](docs/how-it-works.md#what-it-remembers) has the whole list.
  - A call that a header rules out is asserted, with the reason. Where asserts are off, it does nothing and logs an error. Asserts follow vkmLog's `VKM_LOG_ASSERTS`.
- **Fixed**:
  - One driver corrupted memory when it was asked whether a program had linked while it compiled others. No program is checked now until the driver compiles none.
  - A long label is cut to its end, where a path has its file name. The driver refused it before.
  - A stream refuses a size that does not fit in 32 bits, which wrapped round before.
  - An anisotropy that is not a number is refused. It crashed one driver.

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
