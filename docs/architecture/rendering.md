# Rendering

For someone who changes the renderer, a backend or what is drawn: how a frame gets from a scene to the screen, and what may happen when. Writing a shader is in the [guide](../guide/shaders.md).

## Two backends, one API

Vulkan 1.3 (dynamic rendering, synchronization2) and OpenGL 4.5 implement the same `GpuResourceManager` and `Renderer`, so nothing above them touches a native API type. A program names the ones it can use, and its desktop starts the first that can, so the editor falls back from Vulkan to OpenGL.

The graphics start once, with the desktop, and open any number of windows after that:

```cpp
backends::SDLDesktop desktop({ GraphicsApi::Vulkan, GraphicsApi::OpenGL });
OpenedWindow opened = desktop.OpenWindow(data);
// opened.Window, opened.Surface, and desktop.Graphics().Device, ->GPUResources, ->Renderer
```

- It throws why each API couldn't start when none can. Opening a window throws too when its surface can't be made, and by then there is no falling back, so the editor says why and names `--opengl`.
- **A `Surface` is what a window is drawn to,** and only names things of the backend. Closing the window waits for the GPU and removes them, so the desktop has to outlive its windows.
- The device has to outlive the resources and the renderer. `GraphicsBackend` declares its members in the order that destroys them right.
- **The backends know no window.** `SDLDesktop` hands them what only SDL can make: the Vulkan surface, and on OpenGL how to make a window current and swap it.

## GPU resources

Buffers, textures, shaders and materials are named by a `Handle<Tag>`: an index and a generation, so a stale one is noticed. What a pass draws to is a texture like any other, made with the usage for it, and can be sampled or shown in the UI if it was made with `TextureUsage::Sampled` too.

**Destroying kills the handle at once and frees the object later.** The object goes into a `RetireQueue`, stamped with the last frame that may use it, which is the next one to be submitted. That number never goes down, so the oldest is always in front.

- Vulkan frees once it waited on the fence of a frame, for that frame and those before it. OpenGL frees at the start of the next frame, as GL orders the frees after the commands already issued.
- The queue also holds what no handle names, such as the pipelines cached for a destroyed shader and the staging buffers of texture updates.
- So a destroy is safe in the middle of a frame, and nothing waits for the GPU. Creation is immediate.
- The two release calls and `RecordPendingUploads` are where a render thread will take over.

**What may change, and when:**

| Resource | Updating it |
|:---------|:------------|
| Dynamic and Stream buffers | as often as every frame. A frame draws what the buffer held when it was submitted. Vulkan keeps `kMaxFramesInFlight + 1` copies for that, and OpenGL orphans the storage. |
| Static buffers | not at all |
| a region of a texture without mips | also while recording. Vulkan stages the data and copies it in the next frame, OpenGL writes at once. |
| a material | as a whole, between submits |

**A material is updated whole.** `UpdateMaterial` gives it a `MaterialProperties`, and what that leaves out goes back to the shader's default. Vulkan keeps `kBufferVersions` uniform buffers and descriptor sets for each material and writes the next one, so an update allocates nothing.

- Reflection gives each property an exact type, and a value of another one is skipped with a warning. A material asset has only floats and vectors, which `MaterialValues` converts: ints are rounded, and a float for a vector is still written, with a warning. A matrix can only be set from C++.
- **Empty texture slots** sample a default that every backend has, one for each `ShaderTextureDefault`, as the shader's `@default` says.

## Frames and passes

A frame is recorded into a `FramePacket` through a `FrameRecorder`: an ordered list of passes, the objects' transforms and the lighting. **Recording makes no GPU calls,** and `Submit` does all of the GPU work, from waiting for the frame's slot to presenting every window.

```cpp
FrameRecorder frame = renderer.BeginRecording();
frame.Lighting().Lights = lights; // starts empty every frame

ObjectId object = frame.AddObject(transform); // usable in every pass of this frame

// One pass draws all of the shadow views, each into its own tile of the atlas
PassBuilder shadows = frame.AddPass({ .Name = "Shadows", .Depth = shadowAtlas, .Clear = { .Flags = ClearFlags::Depth } });

for (const ShadowView& shadow : frame.Lighting().Shadows)
{
    ViewId view = frame.AddView({ .ViewProj = shadow.Shadow.ViewProj, .CameraPosition = shadow.Eye }, shadow.Viewport);
    shadows.DrawMesh(mesh, materials, object, { .Variant = ShaderVariant::Depth, .View = view });
}

frame.AddPass({ .Name = "Scene", .Colors = { sceneColor }, .Depth = sceneDepth, .View = camera, .Reads = { shadowAtlas } }).DrawMesh(mesh, materials, object);

// What is drawn on top of the scene, in the order it was recorded
TextureHandle backBuffer = frame.Present(opened.Surface, opened.Window->PixelSize(), VSync::On);
frame.AddPass({ .Name = "UI", .Colors = { backBuffer }, .Kind = PassKind::Overlay }).Draw({ .VertexBuffer = vertices, .IndexBuffer = indices, .Material = material, .Scissor = clip });

renderer.Submit(std::move(frame));
```

- **Passes run in the order they are added.** A `PassBuilder` refers to its pass by index, so it stays valid while more are added.
- **A pass names the textures it draws to:** up to `kMaxPassColors` colors, a depth, or both, all of one size. `Colors[i]` is what the shader's `SV_Target<i>` goes to. An empty one keeps its place, and a color that the shader has no output for keeps what it holds.
- **The back buffer** is a texture too, which `Present` gives for a surface. Its handle stays the same when the window is resized. A pass draws to it alone, without other colors or a depth, and it can't be sampled, updated or destroyed.
- **A frame shows the surfaces it presents,** with one submit, and needs none. `Present` only records the surface, its size and whether showing it waits for the display (`VSync`), so that can change from one frame to the next. The same surface twice is one, as it was first presented. One that nothing drew to is black. A window that nobody sees (`Window::IsVisible`) is best left out.
- **A hidden window's back buffer** is an ordinary texture, which can be read back. A shown window's can't.
- **A pass says what it samples** in `Reads`, and the Vulkan renderer makes that readable before it starts.
- **Mistakes are logged once in debug builds** (`frame_validation.hpp`). A pass whose textures can't be drawn to together, or were destroyed, is skipped in every build. One that samples its own textures or what a later pass writes is only warned about.
- **A pass can draw from many cameras.** A draw may name a view of its own, with a part of the textures as its viewport. That is how one pass draws all shadows. The pass's `Clear` is for its whole area.
- **A `Scene` pass is sorted:** opaque draws first, grouped to rebind little, then transparent ones from the farthest to the nearest. Each mesh sorts as a whole, by the center of its bounds, so ones that cross can blend in the wrong order.
- **An `Overlay` pass keeps the recorded order,** blends everything and has no depth. That is a setting of the pass and not a render mode, as render modes are saved in `.mat` files and offered in the Inspector.
- **Ids are of one frame.** `FrameId<Tag>` is an index into a table that starts empty every frame, so it has no generation. A default id means the identity for an object, the pass's view for a view, and the material as it is for properties.
- **Properties for one draw:** `AddProperties` gives an id for values and textures that go on top of a draw's material, without making one. It is for what changes every frame, like the exposure, and for the UI, whose images are all one material. The rules are in one header for both backends (`draw_material.hpp`). Both size what they need from the frame before it is drawn: one buffer and one descriptor pool for each frame in flight on Vulkan, and one buffer on OpenGL.

The renderer keeps one `FramePacket` for each frame in flight and reuses its memory. Fences, semaphores and per-frame buffers stay inside the Vulkan renderer.

**What the backends keep for passes:**

- Vulkan's pipelines are cached by the formats a pass draws to and not by its textures, so resizing a view compiles nothing.
- OpenGL caches a framebuffer for each set of textures, and deletes it with the first of them that goes.
- A backend's surface is beside its back buffer in the resources. Vulkan's swapchain images stay in `VulkanSurface`: the back buffer's handle only describes them, and `VulkanRenderer::AttachmentOf` finds the one of this frame. On OpenGL it stands for the window's default framebuffer.
- A swapchain is made again in `Submit` when the size or the VSync it is given changed, or it is out of date. If it can't be made, only the passes of that window are left out. Making it waits for the GPU, so turning VSync on or off is a small hitch.
- **One OpenGL context draws to every window.** It was made on a hidden window of its own, and a pass to a back buffer makes that window current first.

## Drawing a scene

`SceneRenderer` reads a scene and records passes. It draws the shadows once, and then the scene from each view it is given, so the editor shows a scene from two places in one frame.

1. Shadows
2. Outline mask, if the view has something outlined
3. The scene, into the view's `SceneTargets`, an RGBA16F color and a depth, in linear light. Values can go well above 1.
4. Tone mapping, into the color of the view's pass: exposure, then GT7 or only clamping, then the sRGB encoding
5. The outline, after the tone mapping, so that it stays the color it was set to

Meshes and materials are looked up by id every frame, so one that was made again shows at once.

**A slot without a material** draws the engine's default one. A material that was chosen but is missing or broken draws `M_Missing`, an unlit magenta, in every pass: a broken reference has to show, and no pass may leave the mesh out.

**The outline** draws the selection a second time into a depth mask, which `S_Outline` turns into a line. That is costly on large meshes, and [#60](https://github.com/veresdomonkos/Crimson/issues/60) moves it to the stencil buffer.

**The lit shaders** each have their surface code written out in a file of their own, so a change to how a surface is lit has to be made in all of them. Light units and color are as in glTF, see [Color and light](../guide/shaders.md#color-and-light).

## Shadows

`BuildShadowViews` gives lights tiles of one depth atlas: one for a directional or spot light, six for a point light. The atlas is 4096 x 4096 with tiles of 1024, and it is the only limit on how many lights cast shadows. What doesn't fit is warned about and stays unshadowed.

- **One pass draws them all,** so the number of shadows isn't limited by passes. Nothing is culled per view yet, so every caster is drawn once for each.
- **The seams of a point light:** its six faces are drawn wider than 90 degrees, by the filter size plus a texel. The face is chosen from the point the lookup projects. So filtering across a seam stays in shadow.
- **The filter size** is one constant for C++ and the shader (`kShadowFilterRadius`).
- **A directional light** covers one fixed area of the world. There are no cascades yet.

**Depth versions.** The shadows and the outline mask draw each mesh with its own material in `ShaderVariant::Depth`: its shader's `VSMain`, and its `PSDepth` if it has one. So a cutout's holes, and a shader that moves vertices, show in the shadow. Every material draws there as opaque. Without a `PSDepth` there is no pixel stage at all.

## Shaders

HLSL goes through glslang to SPIR-V, which SPIRV-Tools legalizes and validates before either backend gets it. Vulkan takes it as it is, and SPIRV-Cross makes GLSL of it for OpenGL. Reflection reads the interface before the unused resources are removed, so a texture that a shader declares and never samples is still a slot. Compiling is most of the time of opening a project, so the [import cache](importing.md#the-import-cache) keeps the results.
