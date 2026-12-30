# How vkmOpenGL works

This page explains what each part of the library does behind its headers, and why it does it that way. It also has the one list of what the library remembers between calls. The [README](../README.md) says what the parts are for, and the headers say how to call them. Read a section here before you change that part, before you add `gl*` calls of your own, or when a call surprises you.

## Loading

`load()` takes a lookup from the program: a function that finds an OpenGL function by its name. A window library has one, and so does EGL. The library fills its loader, glad, through it (`modules/glad`). So it links no OpenGL library and no window library, and a context from any window system loads in the same way. Every call the library makes goes through what that lookup found, and so does every call your own code makes through `core/gl.h`.

## Objects

**An object is made whole by its constructor, and replaced by assigning a new one.** A texture never changes its storage, for example, so no other object is left with a name whose storage has changed. Objects are made through direct state access (`glCreate*`), which binds nothing. The one exception is a texture view, whose name comes from `glGenTextures`, because `glTextureView` takes only a name that was never bound.

**Every object's name is deleted in one place.** `Object` knows what kind of object it holds. So one function deletes the name in the way that kind needs, and makes the library forget it.

**One `Texture` class covers the five kinds that a shader samples,** because they allow the same operations: storage, uploads, mipmaps, sampling and images. A multisampled texture allows only storage, reads of one sample and being drawn into. It is a class of its own, `MultisampleTexture`, so there is nothing else to call on it by mistake.

**There is one `Buffer` class,** because a buffer has no kind in GL 4.5. Each bind says whether it is read as vertices, indices, a block or draw commands.

**A rectangle is uploaded from a buffer, never from memory.** A driver may lay a texture out in memory to suit whoever writes it, the CPU or the GPU. When the two take turns, it may lay the whole texture out again each time, and for a large texture that takes longer than a frame. When the pixels come from a buffer, the GPU does the writing every time. Two things follow from this:

- A driver may lay a new texture out for the CPU at its first upload, even one from a buffer. So before a texture's first rectangle, the library has the GPU copy one block of undefined texels to the place where the rectangle then goes.
- The first draw into a texture may lay it out again as well, whatever wrote it before. If you will draw into a large texture, do so once while it holds nothing yet.

A rectangle is a `TextureRegion`, whose level, layer, offset and size each have a name. Six numbers in a row would be easy to pass in the wrong order.

## What it remembers

Binding what is already bound costs a driver as much as a new bind. So the library remembers what it last bound and set, and skips a call that would change nothing. What it remembers of the context itself is one record (`vkm_opengl/detail/state.h`). `load()` starts the record anew, so nothing of an earlier context stays in it. It then sets OpenGL to what the record says, because the context may have been drawn in before. Only the texture units stay as they are, and each counts as unknown until its first bind.

The list below is everything that it remembers of OpenGL. Texture units, vertex bindings and draw buffers are remembered up to a number that every driver has, and a call past that number always reaches OpenGL.

- **Drawing state:** the depth test, its comparison and depth writes; blending and its factors; face culling, the faces that are culled and the winding of a front face; the color mask for all draw buffers together; the scissor test; the polygon mode and offset; alpha to coverage; and depth clamping. These are set in `core/context.h`. The viewport, the scissor rectangle, clip control, seamless cubes and a color mask for one draw buffer are not remembered.
- **Bindings:** the texture in each texture unit, the vertex array, the framebuffer, the program in use and the buffer of indirect draw commands.
- **Attachments:** which texture each framebuffer holds at each attachment point. When a texture is deleted, OpenGL detaches it only from the framebuffer that is bound. Any other framebuffer would keep its storage alive. So the library detaches it from each one that holds it.
- **Blocks:** each `Block` keeps a copy of what its buffer holds, and sends only a value that differs.
- **Uniforms:** each program remembers the location of every uniform it was asked for, and the value last sent there. A reload gives it a new program, and it forgets them all.
- **Framebuffers:** each remembers its draw buffers and its read buffer. The window's are not remembered, because every `FrameBuffer` made by default, or moved from, is that same framebuffer.
- **Textures:** a `Texture` and a `TextureView` remember how they are read, their `Sampling`. A `Texture` also remembers that its first rectangle has gone up ([Objects](#objects)). A swizzle is not remembered, so each `setSwizzle()` sends it.
- **Vertex arrays:** each remembers which buffer feeds each of its bindings.
- **Objects kept in use:** every living texture and buffer, in the order made, which of each an `InUseRing` copies from next, and how many of the textures it has met ([Memory kept in place](#memory-kept-in-place)). A view takes no turn, as it holds no memory of its own.
- **Names:** how many names the living objects, fences and timer rings hold. While there are any, `load()` takes no other context (`core/load.h` says why).
- **Limits:** the highest anisotropy, the longest label and the number of color attachments that the driver allows, and the bits of the GPU's timer, which `load()` asks for once.
- **Compiling:** whether `compileInParallel()` gave this context's compiles to threads of the driver's own. That decides whether a program is built as it is made, or later.

**A deleted name is forgotten at once,** because the driver may give the same name to the next object that is made. If a binding still remembered it, the new object would look as if it were bound already. Two cases need more than that:

- **A texture unit** whose texture was deleted counts as unknown until its next bind. OpenGL unbinds a texture only from the target of its own kind, and a texture of another kind may still be bound in the same unit.
- **A vertex array** may still be fed by a deleted buffer. OpenGL keeps that buffer alive until the array is fed again or deleted. So the library counts the buffers it has deleted, and after each deletion an array sends its next feed again.

### What your own calls must put back

All of this is right only while the library alone makes these calls, for one context and from one thread. If your own code makes one of them with `gl*`, or if another library does, put back what was there before. Suppose you set a uniform with `glProgramUniform*`, and then set it through the library to the value it last sent. The library takes that value to be there still, so it sends nothing, and yours stays.

The settings for copying pixels fall under the same rule. The library counts on two things:

- **Rows are tightly packed,** in uploads and in readbacks. `load()` sets their alignment to 1 once. At OpenGL's own alignment of 4, a row whose length is not a multiple of four bytes would be read skewed, and the last rows would be read past the end of your memory.
- **An upload reads from the program's memory, and its rows are as long as what it fills.** These are OpenGL's own settings, which `load()` sets once: no buffer is bound for pixel unpacking, and the row length is 0. Uploading a rectangle needs others, so it sets them for its own call and then puts 0 back. It does not remember them, because another library that uploads through the same context may set 0 itself, and vkmOpenGL would not see that.

## Shaders

**An error is reported once.** Whatever stops a program, a missing file or a compile error, throws one exception, and whoever made the program reports it. The constructors of `Shader` and `ComputeShader` say what can go wrong. A reload throws nothing, and logs the error instead.

**Programs are built on the context's thread.** `compileInParallel()` lets the driver compile and link on threads of its own. A host gives it a few programs in each frame, and once they have all compiled, checks a few in each frame (`shader/shader_builds.h` says why). No program is checked, nor built at its first use, while the driver compiles another: one driver corrupted its heap when it was asked then. Two other ways gain nothing on the driver where they were measured. One is to build on another thread, in a context of its own. While that driver builds a program, every OpenGL call in the process waits, on any context and any thread, so the frame would still wait. The other is to build programs in another process and load the result. The driver then builds each program again at its first draw.

**Where they are read from** can be changed only while no program lives, because a living one was read from the old folders. The include folder is there so that a stage can name a shared file such as `camera.glsl` without saying how far up it is. `ShaderSources` (`shader/shader_sources.h`) says what each folder is for.

**Hot reload** watches every live shader, meaning every `Shader` and `ComputeShader` that holds a program. Each adds itself to the list of live shaders when it is made, so nobody has to register it, and none can be forgotten. The list holds its address, so a shader can be neither copied nor moved.

- Each program notes the files that its last build read: its stages and every include. So saving one shader rebuilds only the programs that read it, not all of them, each of which would hold up the frame.
- A file that changes in a program's own folder rebuilds that program too, even if it was not read before. It may be a stage that the program lacked, or an include that is now found before the one in the include folder.
- A build that fails notes what it read too, and the include that it could not open. So the fix is seen whichever file it is made in.
- The look at the files is a call of its own, `lookAtShaderFiles()`, because asking the disk about every file can take longer than a frame has to spare. It makes no OpenGL call, so a host can run it on a thread that it has, and then give what it found to `reloadChangedShaders()` on the context's thread. The library starts no thread for it, because one that a DLL starts can hang a Windows program as it ends.

## What the driver compiles

GLSL has no `#include`, so the library writes one text for each stage and gives the driver that. The text starts with the `#version`, the prelude and the program's defines. Then comes the stage's file, with every file it includes copied in where its `#include` stood. Read this section when a compile error names a line you do not expect, or before you change `shader/shader_preprocess.cpp`.

**Each copy stands in a guard,** so a file that is included twice is compiled once. This is what is written for `#include "noise.glsl"` on line 3 of a program's first stage:

```glsl
// # include "noise.glsl"
#line 3 1
#ifndef VKM_INCLUDED_2
#line 1 2
// ... the text of noise.glsl ...
#define VKM_INCLUDED_2
#line 3 1
#endif
#ifndef VKM_INCLUDED_2
#line 3 1
#error the conditional groups of the file included here do not balance
#endif
#line 4 1
```

The `#include` itself stays as a comment. It gets a space after its `#`, as does every `#include` in the text, because one driver's shader cache treats a text with that word in its own way (`shader/shader_preprocess.cpp` says how).

The library reads lines as GLSL does: a backslash at the end of a line joins the next line to it, and a comment counts as a blank. It writes each line as the file has it, ended by a line feed.

**A file is copied every time it is included, and the driver picks the copy that counts.** The library does not work out which conditional groups (`#if` to `#endif`) are compiled, because drivers read directives in different ways, above all in a group that they skip. The first copy that the driver compiles to its end defines the guard, and the guard skips the others. Two things follow:

- Every include is copied with all of its own includes. A file that many others need is best included by the stage alone.
- A file that includes itself, directly or through others, is not copied into itself again. That is how a cycle ends.

**A file must close the conditional groups it opens,** and no others, because the guard is a group around it. The check after each copy finds some files that break this rule: it is the `#error` above, and it is reached when the guard was not defined. It cannot find all of them, because no macro can see which groups the driver compiled. `ShaderSources` (`shader/shader_sources.h`) says what it does find, and what else a file may not hold.

**Compile errors name the line in its own file.** GLSL counts lines in numbered texts and knows no file names, so a `#line` directive gives each file a number and starts its lines from 1. The number is the file's place among those that the program read, from 1, and the prelude and what else comes before the stage has 0. The exception of a failed build says which file each number stands for.

A `#line` is written at the start of each file. After a file's first include, one is also written after each line that holds a `#` in its code, because such a line may end a group, and a driver reads no `#line` inside a group that it skips. When the groups of every file balance, the driver then counts as the file does, with one exception: after a file's first include, it may give another number to a line inside a group that it skips, or to the line that ends one.

## Per-frame data

A frame is everything that is issued from one `endFrame()` to the next, even when it wrote nothing to the ring. `StreamRing` gives each frame a region, a buffer of its own. `buffer/stream_ring.h` says how it and `DeviceStream` work, when each moves to a larger buffer, and how a program that must not allocate memory while it runs keeps the ring from growing.

**A region at a time.** Making and mapping a large buffer can take longer than a frame has. A ring makes every region's buffer in one frame: its first, or, when it sizes itself, the first that writes. A ring that grows makes the open region's alone. Each other region moves to one as large when it next opens, so the growth of the other regions is paid one buffer a frame. A frame that outgrows its own region while it writes makes one more each time. `reserve()` gives the regions room in the same way, and `sized()` says when the last has it, so a program can end frames behind a loading screen until it does.

**Why a region is safe to write.** A frame writes into the region of the frame that came `StreamRing::FRAMES_IN_FLIGHT` before it, and only when the GPU is done with that frame. The constant's comment says which frames those are. Any other count would be safe too.

**An empty frame has no fence.** The ring learns that the GPU is done with a frame from a fence, which `endFrame()` places. A fence makes the driver hand its commands to the GPU early, and that costs the CPU time. So a frame that neither wrote bytes nor retired a buffer gets none. It still counts as a frame: the ring waits in it, as in any other, for the frame that came `FRAMES_IN_FLIGHT` before it. So a program with several rings can end all of them in every frame.

**How long a frame's data is read.** It follows that nothing drawn up to the end of a frame that wrote to the ring is read any more once `FRAMES_IN_FLIGHT` more frames have ended. Use the same count when you must keep something else until no frame reads it, such as a texture. Start the count at a frame that wrote, because the ring does not wait for one that did not.

## GPU time

A `TimerRing` measures spans of commands. `buffer/timer_ring.h` says what a span is and when it can be read.

**A span is two timestamps** (`glQueryCounter`) and not one `GL_TIME_ELAPSED` query, because only one of those can run at a time. OpenGL makes a timestamp available only when every earlier one is. So a read asks only whether the stop's is there, and the spans come back in the order they started.

**Nothing waits for a slow reader.** When a span was not read before its slot is needed again, the slot's queries are written again. OpenGL then keeps only the new result, and the old span counts as dropped.

**Why it holds one frame more than `StreamRing::FRAMES_IN_FLIGHT`.** While a frame starts its spans, those of the `FRAMES_IN_FLIGHT` frames before it may still be unread. When the program writes to a `StreamRing` in every frame, the oldest of these frames is finished, because the ring waited for it. If the program also reads in every frame, it takes those spans before the next frame needs their slots.

**A GPU time on the CPU's clock.** `GpuClock` reads the GPU's time (`glGetInteger64v(GL_TIMESTAMP)`) between two reads of the CPU's, and takes the middle. The GPU's time was read somewhere in between, so half of how long the reading took is how far it can be off. That call makes the driver catch up with the commands issued so far, and one that runs GL on a thread of its own makes the caller wait for that thread, so the clock reads rarely. The clocks drift apart by a constant rate, so the clock waits twice as long after each reading while what it places stays within the readings' errors, and once the drift shows, about as long as the drift takes to reach one reading's error. A slow reading has a large error, so it comes rarely: the readings take about the drift's share of the time, whatever one costs. A timer with no bits places nothing.

**A software driver may time only part of the work.** Mesa's llvmpipe takes a span's times as it rasterizes, after the commands are flushed, much as a GPU does. But it copies a buffer, and runs a compute shader, inside the call itself. While a framebuffer is bound, a span around either of them therefore reads almost nothing. That work costs the CPU its time, at the call.

## Memory kept in place

A driver may move memory that the GPU left unused for minutes from video memory to host memory. The frame it does that in waits in its swap, however little it moves. What is used again moves back, and that frame waits too. A program keeps memory that it does not use in every frame: room made ahead, a picture for later, the targets of an effect that is off screen.

**A copy is a use.** `InUseRing::touch()` copies one texel at the corner of a texture's level 0 into a texture of the ring's own, or one block where the format stores blocks. It copies the first word of a buffer into a buffer of its own. A copy needs the same format at both ends, and the same count of samples, so the ring makes one small texture for each format. It makes it at the first call after a texture of that format comes, not at that texture's turn, so that no texture is made in a frame long after.

**Every object takes its turn once a round.** The library keeps every living texture and buffer in the order made. Each call takes the turns that its time is worth, at the pace that brings every object round once in `InUseRing::ROUND`, and goes on where the last call stopped. So the copies follow the count of objects, not the frame rate. An object made since joins at the end of the round. One deleted gives up its turn, and no other loses one. The ring's own objects take turns but copy nothing.

**Why a round is a minute.** A driver checks for unused memory some minutes apart, and moves what the GPU left unused for minutes before the check. A copy once a minute has been seen to keep a texture in place through those checks. That is the only gap known to be safe, and a longer one would save almost nothing: a round of a minute is a few copies a second, even for thousands of objects.

**Call it where no draw writes a texture,** such as after a frame's last pass, so that a copy does not wait for a draw.

## Debug features

`VKM_OPENGL_CHECKS` asks for an error after every call. On a driver that runs on a thread of its own, each question waits for that thread. A build without the checks can use the driver's debug output instead, after a call to `enableGLDebugLogging()` (`core/debug.h`). That makes nothing wait, but a message may come later than the call that caused it, and a driver may send none to a context that was not made for debugging.

A program that ships uses neither, and can still ask whether the driver has run out of memory: `ranOutOfMemory()` (`core/debug.h`). OpenGL keeps an error until somebody asks, so one question after a world has loaded finds what went wrong on the way.
