# How vkmOpenGL works

This page holds the reasons behind what the headers state, and the one list of what the library remembers between calls.

## Loading

`load()` takes the consumer's lookup of OpenGL's functions - its window's, or EGL's - and fills glad's loader with it (`modules/glad`, generated once, for the version and extensions its header names). So the library links no OpenGL library and no window library, and a context from any window system loads alike. Every call the library makes, and a consumer's through `core/gl.h`, goes through what that lookup found.

## Objects

Objects are made through direct state access (`glCreate*`), a texture view alone through `glGenTextures`, as `glTextureView` takes a name never bound. Each is made whole by its constructor, and remade by assigning a new one: a texture never changes its storage, so nothing holds a name that went stale. `Object` knows what kind of object it names, so a name is deleted the one way its kind is, through the record below.

A texture is one class for the five kinds a shader samples, as they allow the same operations: storage, uploads, mips, sampling, images. A multisampled texture allows storage, a per-sample read and an attachment alone, so it is a class of its own, with nothing else to call. GL 4.5's buffers have no kind - one is bound as vertices, indices, a block or draw commands as each bind says - so there is one `Buffer`.

## What it remembers

A bind of what is bound already costs the driver as much as a new one, so the library remembers what it bound and set, and skips a call that changes nothing. What it remembers of the context is one record (`vkm_opengl/detail/state.h`), which `load()` starts anew, so nothing of a context before outlives it:

- **Raster state:** what `core/context.h` sets: the depth test, its comparison and depth writes; blending and its factors; face culling, the faces culled and the front face; the color mask for every draw buffer; the scissor test; polygon mode and offset; alpha to coverage; depth clamp.
- **Bindings:** what each texture unit holds, the vertex array bound, the framebuffer bound, the program in use and the draw-indirect buffer are in the record, which every bind of them goes through. Every object is deleted through it too, and forgotten wherever it is remembered: the driver hands a deleted name out again, and a binding remembered by that name would read as made. A unit whose texture is deleted is not known again until its next bind, as GL unbinds the texture from its own target alone and another kind's may still be bound there.
- **Attachments:** what texture each framebuffer holds at each point. GL lets go of a deleted texture only where the framebuffer holding it is bound; held by another, its storage would live on there. So a texture's deletion detaches it from every framebuffer the record says holds it.
- **Blocks:** each remembers what its buffer holds, as it last sent it, so a send of the same bytes goes no further.
- **Uniforms:** each program remembers the value a setter last sent each location, and forgets them all when a reload replaces the program.
- **Framebuffers:** each remembers its draw and read buffers, but the window's: every `FrameBuffer` made by default, or moved from, is that one framebuffer.
- **Names:** how many objects and fences hold a name: `load()` loads no other context while one does, as its name there may be another object's, which a call through it would write or delete.
- **Compiling:** whether `compileInParallel()` handed this context's compiles to a thread of the driver's own, which decides whether a program is checked as it is built or at its first use.
- **Textures:** a `Texture` and a `TextureView` remember their `Sampling`, as `sampling()` answers it. A swizzle is not remembered: each `setSwizzle()` sends it.
- **Vertex arrays:** each draw binds the array it is called on, and each array remembers what feeds its bindings; a buffer's deletion is counted, and a feed remembered at another count is made again. A buffer deleted while an array that is not bound reads it lives on, as GL keeps it, until the array is fed anew or deleted.

This holds for one context, used from one thread, while vkmOpenGL alone makes these calls, or what makes one behind its back puts back what was there: a program's uniform set by a `glProgramUniform*` of the consumer's own, then set through the library to the value it last sent, keeps the consumer's. The rows of pixels `load()` sets tight hold on the same terms: at GL's own alignment of 4, a row whose bytes are not a multiple of four is read skewed, and past the end of the caller's buffer.

## Shaders

A program that does not build says so once: whatever stops it, a file or the driver, is one exception (`Shader`'s and `ComputeShader`'s constructors say what can), which its caller reports. At startup that is the host; a reload keeps the program it had and logs why. GLSL numbers a line by a source string, not a file, so the preprocessor gives each file a number by `#line` and keeps its own line numbers, and the exception says which file each number is (`preprocessShaderSource` says where a driver may number a line otherwise). An include is inlined where it stands, in a guard, every time but within a cycle (`preprocessShaderSource`): the drivers read a group's directives each its own way, most of all in a group they skip, so the preprocessor reads no group, and the groups a driver takes decide which copy it compiles. The guard is defined at a copy's end and checked after the copy, but no macro sees a group the compile takes, so the check cannot stop every file whose groups do not balance: `ShaderSources` says where it does. A file is copied wherever it is included, its includes with it, so one that many files need is best included by the stage alone.

**Built on the context's thread.** `compileInParallel` hands a program's compile and link to a thread of the driver's own, and a host checks those done a few a frame (`checkNextShader` says why). Building on another thread, in a context of its own, gains nothing on the driver measured: while it builds a program every GL call of the process waits, on any context and any thread, so the frame would wait in its own calls instead of in the check. Nor does a program built in another process carry over: its binary is built again at its first draw.

**Where they are read from.** `setShaderSources()` names a root, which a program's folder is named under, and an include folder under it, which an `#include` not found beside its file is read from, so a stage names a shared file (`camera.glsl`), not its depth below the root. It is set while no program lives, before the first is made or once every one is gone, as one living would have been read from another.

**Hot reload.** A `ShaderBase` that holds a program joins the live shaders (`shader_reload.h`) itself, so the list is right without a caller opting in, and is never moved, as the list holds its address. Each program notes the files its last build read, its stages and every include, so a file written, added or removed under the root rebuilds the programs that read it, and those whose folder holds it, where a file added may be a stage a program lacked or an include it reads before the include folder's: saving one shader rebuilds its own program, not every program, each of which would hold a host's frame. A build that failed notes what it read too, the include it could not open among them, so the fix is seen in whichever file it is made.

## Per-frame data

`StreamRing` and `DeviceStream` say in `buffer/stream_ring.h` how a frame's data reaches the GPU, and why that way. A buffer freed while the GPU still reads it stalls the driver until the GPU is done, so a buffer the ring outgrows, or a device stream's that grows, is handed to `StreamRing::retire()` and deleted once no frame in flight can read it.

## Debug features

`VKM_OPENGL_CHECKS` costs a stall per call on a driver that runs on a thread of its own, so a build without it relies on the driver's own debug output, once the consumer calls `enableGLDebugLogging`: it stalls nothing, but may report an error after the call that caused it (`core/debug.h`).
