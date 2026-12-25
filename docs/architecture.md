# Architecture

How Crimson is put together, for working on the engine and the editor. Writing shaders has its own page, [shaders.md](shaders.md), and building, testing and releasing are in [development.md](development.md).

```mermaid
flowchart TD
    Main[main] --> Desk[backends::Desktop] --> Disp[backends::Display]
    Main --> App[EditorApplication]
    Disp --> Win[Window]
    Disp --> GB[GraphicsBackend]
    App --> Win
    App --> GB
    GB --> Dev[GraphicsDevice]
    GB --> Res[GpuResourceManager]
    GB --> Ren[Renderer]
    App --> UI[ImGuiPlatform and ImGuiRenderer]
    UI --> Win
    UI --> Res
    App --> Mode[ProjectSessionMode]
    Mode --> Session[ProjectSession] --> AM[AssetManager]
    Mode --> GA[GpuAssets]
    GA --> AM
    GA --> Res
    AM --> DB[AssetDatabase]
    Mode --> SR[SceneRenderer] --> GA
    Ren --> Dev
    Ren --> Res
```

## Repository layout

```
Crimson/
  engine/            the engine, one folder for each library (below)
  editor/            Crimson Editor: ui/ (the UI layer) and core/ (the application, its modes and panels), and main.cpp
  tests/             one folder for each library (no GPU), gpu/ (the real backends), support/ (fakes and helpers)
  samples/Demo/      a project with test meshes and materials
  tools/             scripts that make the built-in meshes and the screenshots
  cmake/             embedding files into the executable, linking statically
  docs/              these pages, and the screenshots
  external/          SDL, glad, glm, fmt, imgui, entt, glslang, ImGuizmo, cgltf, JoltPhysics, json, nativefiledialog-extended, spirv-cross, SPIRV-Headers, SPIRV-Tools, spirv-reflect, stb_image, tinyobjloader, tracy, VulkanMemoryAllocator
```

## Libraries

Each library is a folder with its own `CMakeLists.txt`, its public headers in `include/crimson/<library>/` and its sources in `src/`, and CMake links it to only what it may depend on. A header that points the wrong way isn't found, so the build fails.

| Library | Folder | Target | What it holds |
|:--------|:-------|:-------|:--------------|
| core | `engine/core/` | `crimson::core` | the log, events, input, keys, the `Window` interface, file reading and writing, hashing, embedded files |
| renderer | `engine/renderer/` | `crimson::renderer` | the `Renderer` and `GpuResourceManager` interfaces, frames, the graphics types, the shader compiler and reflection, and the engine's shaders |
| backends | `engine/backends/` | `crimson::backends` | `backends::Desktop`, which opens the windows and hands out their events, and what is behind it: SDL, the Vulkan and OpenGL backends |
| types | `engine/types/` | `crimson::types` | `TypeInfo`, the registry, the kinds of value and the fields made of them, asset and entity ids, and the checked pointers `ConstAnyPtr`, `MutAnyPtr` and `AnyValue` |
| assets | `engine/assets/` | `crimson::assets` | typed asset ids, the database, how values are read and written as JSON, importing and its cache, loading, the assets on the GPU, and the engine's materials and meshes |
| scene | `engine/scene/` | `crimson::scene` | scenes and entities, projects, the scene asset, the glTF importer, and the engine's scenes |
| runtime | `engine/runtime/` | `crimson::runtime` | what runs a scene: `Game`, scopes, systems and the changes of components |
| physics | `engine/physics/` | `crimson::physics` | `Physics`, which moves the rigid bodies of a running scene, with Jolt behind it |
| engine resources | `engine/engine_resources/` | `crimson::engine_resources` | `GetEngineResources()`, the one embedded table of the resource folders above. Only the programs link it |
| editor ui | `editor/ui/` | `crimson::editor_ui` | the theme, the widgets, the panel framework and the ImGui glue |
| editor core | `editor/core/` | `crimson::editor_core` | the editor application, its modes, the panels and the project session |

- **Dependencies:** core < renderer < backends, core < types, types and renderer < assets < scene < runtime < physics, and physics < editor core. Types depends on core only, so it knows nothing of assets or scenes: they derive what only their types have from its `TypeRole`. A lower library names nothing of a higher one, not even in a forward declaration. The editor's UI layer depends on core and the renderer only, and editor core on it.
- **Backends are linked only by the executables that open a window:** the editor's `main.cpp` and the GPU tests have the `backends::Desktop`, open a `backends::Display` with it and pass its `Window&` and `GraphicsBackend&` to `EditorApplication`, so the editor core doesn't link them. `crimson_tests` links them too, for the tests of the GLSL translation and of SDL's keys and gamepads in `tests/backends/`. Nothing else sees SDL, Vulkan or OpenGL.
- **Jolt is linked privately by physics,** so including one of its headers anywhere else fails the build. A game without physics leaves the library out.
- **With and without the editor:** `CRIMSON_BUILD_EDITOR=OFF` builds the engine alone, as a game has it. What only the editor needs of a type (labels, ranges, icons, presets) is declared next to the type and is inside `#ifdef CRIMSON_EDITOR` in the headers, so a build without the editor doesn't have it. The definition changes the layout of `TypeInfo`, so it is one setting for the whole build.
- **`src/` mirrors `include/crimson/<library>/`.** A `src/` subfolder with no header folder holds code for one backend or one OS: `sdl`, `opengl` and `vulkan`, and `os/windows` and `os/posix`. What the other folders hold is private to the library, and a test includes only its own library's, through directories set on the test target.
- **A library's `resources/` holds the files it reads:** the renderer's shaders, the assets' materials and meshes, and the scene's own scenes. `crimson::engine_resources` embeds them into one table (`crimson_embed_resources`), and the programs that link it pass it down as a `std::span<const EmbeddedFile>`, so no library reads a global list of them.

## Two backends, one API

Vulkan 1.3 (dynamic rendering, synchronization2) and OpenGL 4.5 implement the same `GpuResourceManager` and `Renderer` interfaces, so code above them never touches a native API type. The backend is picked in `editor/main.cpp`, from `--vulkan` or `--opengl`, before the `EditorApplication` is created.

### GraphicsBackend

One call in the backends library opens a window for an API and makes the backend that draws to it, and hands over ownership of both:

```cpp
backends::Desktop desktop;
backends::Display display = desktop.OpenDisplay(GraphicsApi::Vulkan, data);
// display.Window, display.Graphics->Device, ->GPUResources, ->Renderer
```

`OpenDisplay` throws when either can't start, and nothing half-made is left behind. A caller that wants another API opens a new display, which is how the editor's `main` falls back from Vulkan to OpenGL. The window has to outlive the backend, so `Display` declares them in that order and the backend is destroyed first. Members of the backend are declared so that destruction order is correct (renderer, resources, device). The renderer only holds references; it does not own the device or the resource manager.

### The desktop, windows and SDL

**[SDL](https://www.libsdl.org/) is only in `engine/backends/src/sdl/`,** for windows, the keyboard, the mouse and gamepads. Its audio, rendering and all else is left out of the build. No public engine header includes it, the graphics devices don't call it, and the editor doesn't link it. What the rest of the engine needs from the OS comes through the engine's own types:

- **`Desktop`** (`crimson/backends/desktop.hpp`) is what a program has one of. It opens the displays, and `PollEvents` takes SDL's one queue of events and hands each window its own. It also opens and closes the gamepads as they come and go, and tells all windows about them. Only `main` knows it, and drives the loop: `desktop.PollEvents(); app.RunFrame();`. SDL runs for as long as the desktop or any window lives.
- **`Window`** (`crimson/core/window.hpp`) is the public interface: size, title, focus, the events below, the cursor, text input, what the keys are called and the clipboard. It knows nothing of graphics: the backends library makes the backend for a window it opens.
- **`WindowGraphics`** (`engine/backends/src/window_graphics.hpp`) is what a graphics device needs from the window it draws to: its size in pixels, which is zero while it is minimized, the Vulkan instance extensions and surface, and for OpenGL making the context current, the swap interval, swapping buffers and the function loader. `SDLWindow` implements it next to `Window`. It exists only in `engine/backends/src`.
- **One function chooses the API.** `MakeGraphicsBackend` (`engine/backends/src/graphics_backends.cpp`) holds the one `switch` that makes a backend, for the window that `Desktop::OpenDisplay` opened.
- **`OSWindowHandle`** names the operating system's own window (an HWND, an X11 `Window` or an `NSWindow*`), for what has to refer to it outside the engine. The file dialogs use it as the parent of the native dialog.

### Resource management

- Buffers, textures, render targets, shaders and materials are referenced through opaque `Handle<Tag>` values instead of raw pointers. A handle carries an index and a generation, so stale handles are detectable.
- `ResourceManagerBase<Traits>` provides the pools (`Register` / `Get` / `Take`); backend traits (`VulkanResourceTraits`, `OpenglResourceTraits`) define the native types.
- Textures are first-class resources. A `RenderTarget` only references `TextureHandle`s, so any attachment can be sampled by a material or shown in the UI.
- Swapchain images are wrapped as non-owning textures.
- The assets that are drawn have a GPU copy each, made by `GpuAssets` from the asset manager's data (see [Asset pipeline](#asset-pipeline)). The renderer's own buffers are a `GpuMesh`, and `Mesh` is the asset.
- **Destroying kills the handle at once and frees the object later.** `HandleRegistry::Take` takes the object out of its pool, and `ResourceManagerBase::Retire` puts it in a `RetireQueue` (`retire_queue.hpp`), stamped with the last frame that may use it, which is the next one to be submitted. That number never goes down, so the oldest object is always at the front, and the queue frees from there up to and including the frame that is finished. What it can hold is one variant in the backend's traits, `RetiredObject`: the types behind the handles, and for Vulkan also what no handle names, the graphics pipelines cached for a destroyed shader or render target and the staging buffers of texture updates. The base can't free anything, as freeing is backend code, so each backend says when: Vulkan once the fence of a frame was waited on, for that frame and the ones before it (`ReleaseFinished`), and OpenGL at the start of the next frame, for everything in the queue, as GL orders the frees after the commands already issued (`ReleaseRetired`). Nothing waits for the GPU to destroy something, so a destroy is safe in the middle of a frame, and a destroyed material or texture that frames in flight still draw with stays alive for them. Creation stays immediate. The two release calls and `RecordPendingUploads` are where a render thread will take over.
- **Every backend has the default textures a shader's slot can ask for**, one for each `ShaderTextureDefault` (white, and a flat normal map), so a material whose slot is empty samples what its shader's `@default` says.

## Frames and passes

A frame is recorded into a `FramePacket` through a `FrameRecorder`: an ordered list of passes, the frame's object transforms and its lighting. Recording makes no GPU calls; `Submit` does all of the GPU work, from waiting for the frame's slot to presenting.

```cpp
if (!renderer.CanRender()) // a minimized window
    return;

FrameRecorder frame = renderer.BeginRecording();
frame.Lighting().Lights = lights; // starts empty every frame

ObjectId object = frame.AddObject(transform); // usable in every pass of this frame

// One pass draws all of the shadow views, each into its own tile of the atlas
PassBuilder shadows = frame.AddPass({ .Name = "Shadows", .Target = shadowTarget, .Clear = { .Flags = ClearFlags::Depth } });

for (const ShadowView& shadow : frame.Lighting().Shadows)
{
    ViewId view = frame.AddView({ .ViewProj = shadow.Shadow.ViewProj, .CameraPosition = shadow.Eye }, shadow.Viewport);
    shadows.DrawMesh(mesh, materials, object, { .Variant = ShaderVariant::Depth, .View = view });
}

frame.AddPass({ .Name = "Scene", .Target = sceneTarget, .View = camera, .Reads = { shadowAtlas } }).DrawMesh(mesh, materials, object);

// What is drawn on top of the scene, in the order it was recorded
frame.AddPass({ .Name = "UI", .Kind = PassKind::Overlay }).Draw({ .VertexBuffer = vertices, .IndexBuffer = indices, .Material = material, .Scissor = clip });

renderer.Submit(std::move(frame)); // false when the frame was dropped, like for an out of date swapchain
```

- A pass is a `PassRecord`: its `PassInfo` and its draws. Passes run in the order they are added.
- `PassInfo` holds the pass's `Name` (shown in Tracy), its `Target` (the back buffer when empty), what to `Clear` it to, an optional `Viewport` to limit drawing and clearing to part of it, the `View` (camera) and the textures the pass samples in `Reads`.
- A draw is a `DrawItem`: vertex buffer, index buffer, material, its properties, object, view, `ShaderVariant`, an optional `Scissor` and a `BaseVertex`. It draws `IndexCount` indices from `FirstIndex` on: unset is the rest of the index buffer, and a draw of 0 is left out. `PassBuilder::Draw` adds one, `DrawMesh(mesh, materials, object, options)` one per submesh, each with the material at its slot in `materials`. A `PassBuilder` refers to its pass by index, so it stays valid while more passes are added.
- The frame's views are a list like its objects. Every pass adds its `View` to it, and a draw uses that one unless it names another (`DrawItem::View`, `DrawOptions::View`) from `FrameRecorder::AddView(view, viewport)`. A view added with a viewport draws only to that part of the pass's target, clipped to the pass's own area, and a view outside that area draws nothing. That is how one pass draws many cameras, like the shadows. The pass's `Clear` is still for the pass's whole area.
- The renderers sort each pass's draws: opaque ones first, grouped by shader, material and buffers to rebind as little as possible, then transparent ones from the farthest to the nearest. `DrawMesh` sets a draw's `SortDepth` to the squared distance from its view's camera to the center of the mesh's bounds. Meshes that cross each other can still blend in the wrong order, as each sorts as a whole.
- **A pass has a kind.** A `Scene` pass sorts as above, and tests and writes depth. An `Overlay` pass keeps its draws in the order they were recorded, blends every one, and has no depth test or write, with its material deciding the culling. That is for what is drawn on top of a scene, like the editor's UI and later gizmos. It is a setting of the pass rather than a render mode, as a render mode is saved in `.mat` files and offered in the Inspector.
- **A draw can be cut and offset.** `Scissor`, in the same space as the pass's `Viewport`, limits it to a rect of the target, cut to its view's area. `BaseVertex` is added to each index, so many meshes can share one vertex buffer. `ShaderDataType::UByte4Norm` reads four bytes as floats from 0 to 1, for colors packed into a vertex.
- **Frame ids and tables.** Objects, views and material properties are each kept in a `FrameTable<Tag, T>` of the frame, and named by a `FrameId<Tag>`, which is an index into one frame's table. They are distinct types, so mixing them doesn't compile, and a default id is none, which each kind gives its own meaning: the identity transform for an object, the pass's view for a view, and the material as it is for properties. They have no generations and no free list, as the tables start empty every frame.
- **Material properties for one draw.** `FrameRecorder::AddProperties(MaterialProperties)` returns an id that `DrawItem::Properties` or `DrawOptions::Properties` names, like `{ .MaterialOverride = red, .Properties = tint }`. A `MaterialProperties` is a set of values and textures, each named by a `PropertyId` (the hash of its name, as `Shader.PropertyToID` is in Unity), applied on top of what the draw's material has, without making a material. A property the draw's shader doesn't have, or one set with a type other than the shader's, is skipped (the second logs once for each shader and property). It is not `DrawOptions::MaterialOverride`, which replaces the whole material. The rules for what a property changes are in one header shared by both backends (`engine/renderer/include/crimson/renderer/draw_material.hpp`): a draw that sets values gets its own copy of its material's uniform block with the values written over it, and a draw with properties binds its own textures. Vulkan allocates one descriptor set for it from a pool, and OpenGL binds the textures to units. Both are sized from the frame before it is drawn, so there is one pool and one buffer for each frame in flight on Vulkan, and one buffer on OpenGL.
- **A material is updated whole.** `GpuResourceManager::UpdateMaterial(material, settings, properties)` gives the material the values and textures of a `MaterialProperties`, laid out by its shader's `ShaderInterface` (the names and types SPIRV-Reflect found: each property has an exact `ShaderDataType`, with the unsigned and matrix cases too), and what the set leaves out goes back to the shader's default. It can be called at any time, between submits: what a frame draws is what the material had when the frame was submitted. Vulkan keeps `kBufferVersions` (`kMaxFramesInFlight + 1`) uniform buffers and descriptor sets for each material and writes the current one, so an update allocates nothing, and OpenGL has one block to write. A typed value has to be of its property's type (`Set("Roughness", 1.0f)` for a float, a `glm::mat4x3` for a `float3x4`), or it is skipped with a warning. A material asset has floats and vectors by name, which `MaterialValues` converts to the property's type: one number is a float, 2 to 4 are the first of a vector's, and an `int` is rounded. A float for a vector, or a vector for a float, is warned about once and still written, with the property's default for the missing numbers. A matrix can only be set from C++. Values that change every frame, like the tone mapping's exposure and the outline's mask, are not set on a material but go through the `MaterialProperties` of each draw.
- **Buffers and textures can change.** Dynamic and Stream buffers are updated with `UpdateVertexBuffer` and `UpdateIndexBuffer`, as often as every frame, and what a frame draws is what the buffer held when it was submitted. Vulkan keeps `kMaxFramesInFlight + 1` copies of such a buffer for that, and OpenGL orphans the storage. A Static buffer can't be updated. `UpdateTexture` replaces a `TextureRegion` of a texture without mips, and can also be called while recording: Vulkan copies the data to a staging buffer at once and records the copy into the next frame, and OpenGL writes it at once.
- Each draw indexes a per-frame buffer of object transforms, filled by `AddObject`, and one of views. Both indices reach the shader in the draw's push constant.
- In debug builds `Submit` checks the passes' `Reads`, and logs once when a pass samples its own target or a texture that a later pass writes.
- Vulkan layout transitions and barriers are handled by the renderer, a pass's `Reads` are made readable before it starts; OpenGL needs none.
- The renderer keeps one `FramePacket` per frame in flight (`kMaxFramesInFlight`), and reuses their memory. Frame-in-flight synchronisation (fences, semaphores, per-frame buffers) is internal to the Vulkan renderer.
- The frame's time, `Time` and `DeltaTime`, comes from a `FrameClock` each renderer owns, and reaches shaders through the frame block.

## Window and input

There is one path from the OS into the engine: the window sends events, and everything else is derived from them. `Desktop::PollEvents` hands each window its own, and the window calls the callback it was given (`Window::SetEventCallback`), once for each:

| Event | When |
|:------|:-----|
| `KeyPressEvent`, `KeyReleaseEvent` | a key changes, with its `KeyPosition`, its `Key` if it has one, the `KeyModifiers` held, and for a press whether it is a repeat |
| `TextInputEvent` | text was typed, in UTF-8, which the keyboard layout and the modifiers decided. Only sent while the window was asked for it. |
| `MouseButtonPressEvent`, `MouseButtonReleaseEvent` | a `MouseButton` changes. What is held when the window loses focus is released then, the keys too. |
| `MouseMoveEvent` | the mouse moved: its position in window coordinates, and how far it moved since the event before |
| `MouseLeaveEvent`, `MouseScrollEvent` | the cursor left the window, or the wheel turned, where right and up are positive |
| `GamepadEvent` | a gamepad isn't as it was: its whole new state, as a `GamepadState`. One that is disconnected is at rest. All windows hear of it, and what is pressed while none of them is focused is ignored. |
| `WindowFocusEvent`, `WindowResizeEvent`, `WindowCloseEvent` | the window's own changes |

- **A key has a position and a meaning,** and they are two enums (`crimson/core/keys.hpp`), so that mixing them doesn't compile. `KeyPosition` is where it is, named by what a US layout has there, for what has to stay in its place, like the keys that move. `Key` is what it types or does in the layout in use, for shortcuts and text fields: on a Hungarian layout, the key at the position Y is the `Key` Z. A key of the keypad is what it is used as, a 5 or Home, and one that types something else, like an ő, has no `Key`. A release has the same `Key` as its press, also when the layout was switched in between. The window drops a key whose position it can't name.
- **`Input` is derived from the events.** `Input::OnEvent` keeps which keys and mouse buttons are down and where the mouse is, and `Update()`, called once a frame after the window sent its events, turns the movement of that frame into `GetMouseDelta()`, and what went down in it into `WasPressed()`, also of a key that is up again. It uses no window, so the tests feed it events directly.
- **Gamepads** reach `Input` only as `GamepadEvent`s. All of them count as one player's: `IsGamepadButtonDown`, `GetPressure` and `GetStick` give what is pushed the furthest on any. `GamepadButton` names the buttons by where they are, and a stick near its middle or a trigger near its rest counts as let go. The state says whether it is a PlayStation controller, and any other counts as an Xbox one. `GetUsedDevice` says which device was used last.
- **Names.** `crimson/core/input_names.hpp` has what each key and button is called in files and where a player reads it, which for a gamepad's buttons depends on the controller. What is printed on a key depends on the layout, so `Window::GetKeyLabel` is asked for that each time it is shown. It has the names of that file for the keys that print nothing.
- **The cursor.** `Window::SetCursorLocked` hides the cursor and keeps it where it was locked, while the mouse moves on without stopping at the edge of the screen. The mouse move events then report the locked position with the real delta, so a UI never sees the hidden cursor wander (SDL's relative mode, with the cursor kept in a rect of one pixel). `SetCursorShape` sets what the cursor looks like, and `GetClipboardText` and `SetClipboardText` read and write the clipboard.

## Rendering

`SceneRenderer` renders in linear light. `Record` draws the shadows once and then the scene from each of the views it is given (`SceneViewInfo`), so the editor shows a scene from two places in one frame and a game gives it one view that ends in the window. A view says what it ends in, its `SceneTargets`, which is the HDR target, and, if something is outlined in it, that entity and the depth target its outline mask is drawn to (`OutlineInfo`). Both targets have the view's size, and a game that outlines nothing has no mask. With `SetToneMapMaterial` set, a frame goes through these passes, 2 to 5 for each view:

1. Shadows
2. Outline mask, if the view has something outlined
3. The scene, into the view's RGBA16F target with a depth buffer. Values can go well above 1.
4. Tone mapping, into the target of the view's pass: exposure, then GT7 (or only clamping), then the sRGB encoding
5. Outline, in display colors, so it stays the color it was set to

Lights are kept in a GPU buffer, in the style of glTF's `KHR_lights_punctual`, and there can be any number of directional, point and spot lights. What the default shader does with them, and what colors and intensities mean, is in [shaders.md](shaders.md).

### Shadows

`BuildShadowViews` assigns tiles of one depth atlas to the lights with `CastsShadow` set: one for a directional or spot light, six for a point light. One pass draws them all: it clears the atlas, and each shadow view is a view of the frame with its tile as the viewport, which the casters are drawn with. So the atlas is the only limit on how many lights are shadowed, and every caster is drawn once for every view, as nothing is culled per view yet. Shaders pick the tile through the light's `ShadowIndex`. Shadows are filtered with PCF, and the filter size is one constant shared by C++ and the shader. A point light's six faces are rendered slightly wider than 90 degrees, by that filter size plus a texel, and the face is chosen from the point the lookup projects, so filtering across a seam between faces stays in shadow. The default atlas is 4096x4096 with 1024 tiles. Lights that don't fit in the atlas log a warning and stay unshadowed. Directional lights cover one fixed area of the world, there are no cascades yet.

### Materials of a slot

A renderer's `MaterialAssets` hold the ids it chose. When it draws, an empty or absent entry draws `engine_materials::Default` (`engine/materials/M_Default.mat`). A chosen material that is missing, or exists but has no GPU copy (a broken shader or file), draws `engine_materials::Missing` (`engine/materials/internal/M_Missing.mat`), an unlit magenta one, in every pass, so a broken reference shows and nothing is left out. `SceneRenderer` asks `GpuAssets::Get` for each slot's material by id every frame, and `Get` gives the missing one for what isn't there, which it recognizes by asking `GpuAssets::IsMissing` of the handle rather than keeping an id of its own. The default material is an engine asset, so `SceneRenderer` resolves its id once and caches nothing against `AssetDatabase::Version()`. What fills a renderer's materials when its mesh is assigned is described under [Sub-assets and defaults](#sub-assets-and-defaults). The tone map and outline materials are held by id too, and set up again in `Record` when their lookup gives a new handle.

### The selection outline

`SceneRenderer` can outline an entity and its children: their meshes are drawn into a mask, and a pass over the whole screen colors the pixels next to it. The color comes from `engine/materials/internal/M_Outline.mat`. Drawing the selection a second time is costly on large meshes; #60 moves it to the stencil buffer.

## Scenes

Scenes are built on [EnTT](https://github.com/skypjack/entt). A scene is two things, as an asset and as something that is open. `SceneAsset` is what a `.scene` file holds: the scene's settings and the entities it has itself with their hierarchy and components, and nothing of what its instances bring. It is an asset in the manager's store like any other, and while a scene is open only saving changes it. `Scene` is the live scene, **opened** from a `SceneAsset` (`Scene::Open`, which copies it and expands its instances under their entities) and **written back** to one (`Scene::WriteTo`). It holds the scene's settings and its entities (`SceneEntities`: the hierarchy and a private EnTT registry), which is what the editor edits, what the renderer draws and what play mode will copy. Data crosses between the two only at those two moments: when a scene is opened, reverted or reloaded, and when it is saved. A scene always has exactly one entity at the top, its **root** (`GetRoot`), and everything else is under it: `SceneEntities` makes it, and it can't be destroyed, moved or have another next to it. Otherwise it is an entity like any other, with components of its own, and moving it moves the whole scene. `CreateEntity` without a parent puts an entity under it. `Entity` is a small handle to one of the entities, and `ConstEntity` the same to only read it:

```cpp
Entity parent = scene.CreateEntity("Lights");
Entity light = scene.CreateEntity("Sun", parent);
light.Emplace<LightComponent>();
light.Patch<LightComponent>([](LightComponent& value) { value.Type = LightType::Directional; });
light.Patch<TransformComponent>([](TransformComponent& value) { value.Position = { 0.0f, 8.0f, 0.0f }; });

const glm::vec3 position = light.Get<TransformComponent>().Position; // reads are const

scene.SetParent(light, scene.GetRoot()); // it stays where it is in the world

const Scene& shown = scene;
ConstEntity sun = shown.FindEntity(light.Get<IdComponent>().Id); // a const scene gives only these, which have no Patch, Emplace or Remove
```

| Component | Contents |
|:----------|:---------|
| `IdComponent` | the entity's id (`EntityID`), written when it is made and kept through saving and loading. It isn't registered, as it is identity and not something to author. |
| `SceneInstanceComponent` | the entity is the root of another scene, which is placed here (`Scene`). See [Scene files](#scene-files). |
| `InstancedComponent` | a mark: the entity came from the scene of the nearest instance above it, so it can't be changed here and isn't saved here. Only expanding an instance adds it. |
| `NameComponent` | the name. It is optional: the editor gives every entity it makes one, and an entity a runtime spawns may have none, nor does the root of a new scene. What to show for those is the editor's to say (`EntityName`). |
| `InactiveComponent` | a tag, present only while the entity is off. `InactiveInHierarchyComponent` is what follows from it for the entity and everything under it. |
| `TransformComponent` | position, rotation (a quaternion) and scale, relative to the parent |
| `RelationshipComponent` | parent and ordered children |
| `WorldTransformComponent` | the matrix that puts the entity in the world, under its parents. Every entity has one, and only the scene writes it (see [World transforms](#world-transforms)). |
| `InactiveInHierarchyComponent` | a tag on every entity that is off, itself or because one above it is. Only the scene writes it. |
| `LightComponent` | type, color, intensity, range, cone angles and whether it casts a shadow. It points along its transform's -Z axis. |
| `MeshRendererComponent` | mesh and material assets, and whether it casts shadows |

Every entity has an id, a transform and a relationship, which can't be added or removed, and the others are optional. Meshes and renderers share one component because there is only one kind of renderer so far. It can be split when something else needs a mesh, such as skinned meshes.

### Components

What the scene files and the editor know of a component, they know from its `TypeInfo` (see [Types](#types)): its id, which files use, its name and its fields. A component describes itself with one function, declared right after the struct and written in a `.cpp`:

```cpp
// components.hpp
void Describe(ComponentBuilder<LightComponent>& light);

// native_components.cpp
void Describe(ComponentBuilder<LightComponent>& light)
{
    light.Named("light", "Light")
        .Icon("sun")
        .Field("type", &LightComponent::Type)
        .Field("intensity", &LightComponent::Intensity).Range(0.0f, 1000.0f)
        .Field("range", &LightComponent::Range).Range(0.01f, 10000.0f).Speed(0.05f).VisibleIf(hasRange)
        .Preset("Light", "Point", [](LightComponent& light, const AssetDatabase&) { light.Type = LightType::Point; });
}

// native_types.cpp
types.Register<LightComponent>();
```

That is all a new component needs: it is saved, copied, undone, searched for assets and drawn in the Inspector from it. What a field is comes from the C++ type of its member, and a member of a type with no `Describe` doesn't compile as a field. A component can't be a field either, as it is on its entity and never inside something else: refer to it with a `ComponentID`.

**Referring to an entity or its component.** A field that names any entity is an `EntityID`, and one that needs a component of it is a `ComponentID<T>` (`component_id.hpp`):

```cpp
struct HealthBarComponent
{
    ComponentID<HealthComponent> Shows; // an entity's Health
};

// Looked up each time it is used, as components move in memory
if (const Entity shown = scene.FindEntity(bar.Shows))
    shown.Patch<HealthComponent>([](HealthComponent& health) { health.Current -= 1; });

bar.Shows = ComponentID<HealthComponent>(player.Get<IdComponent>().Id);
```

- It is the entity's id, and the file has only that. `FindEntity` gives an invalid entity while nothing is set, the entity is gone or it has no such component. Nothing is logged and the id is kept, so it works again once an undo brings the component back.
- It can name a placed scene, which has its root's components, and what is inside one.
- It turns into an `EntityID` by itself, and the other way only when that is written out. Those of two components don't compare.
- In the Inspector only entities with the component can be picked or dropped.
- Two components can name each other, as a header only has to declare the one it names (`struct HealthComponent;`).

- **What a component has besides its fields** is its `ComponentInfo` (`component_builder.hpp`), which `ComponentOf(type)` gives: how an EnTT registry adds, finds, patches, copies and removes one. `Constrain` runs after its fields were set, to keep them consistent, like a spot light's inner cone inside its outer one.
- **In a scene file**, `InlineInFile` puts its fields among the node's own keys, as `position` is, and `InlineFlag` makes a tag one key of the node, as `"active": false` is the inactive tag.
- **In the editor**, `NotAddable` leaves it out of **Add Component** and **Remove Component**, as for the transform, which every entity has. `InHeader(HeaderSlot)` has the Inspector draw it in the entity's header instead of a section: the `Toggle` slot is the checkbox left of the name, and the `Title` slot the name's field, in that order whatever was registered first. `Preset` adds a way to set it up to the Create menu, under the menu name it is given. `SpawnsFrom`, after a field with an asset, makes an asset dropped in the Scene view an entity with the component, and `DropTarget` sets it on the entity under the mouse.
- **A tag**, a component with no members like `InactiveComponent`, is a registered type like any other. It has no value to change, so it is added and removed.
- `native_components.cpp` describes Name, Inactive, Transform, Light, Camera and Mesh Renderer. Id, Relationship, Scene Instance and Instanced are part of what a node is rather than components a file lists, so they have no `Describe` and no public write.
- **A component made at runtime**, like one a script will define (#36), has a `TypeInfo` from the registry and a `ComponentInfo` that whoever makes it fills in, and everything here works on it the same way (see [Types](#types)). Runtime state, such as physics or a script's VM, never lives in an asset or in a scene: whatever runs the scene owns it and follows the components (see [Running a scene](#running-a-scene)).

**Reads and writes are different calls, and the registry is private.**

- `Get`, `TryGet`, `Has`, `Find` and `View` give a `const` component, and a component is changed only through `Patch` (for one that is there), `Emplace` and `Remove`, on `Entity` and `SceneEntities`. One known only by its `TypeInfo` is changed the same way: `Patch(type, fn)` hands the callback a `MutAnyPtr` for the call. The hierarchy changes only through `SetParent`, `SetSiblingIndex` and `Move`, and the settings through `SetSettings`.
- **What is const can only be read.** A `const Scene&` gives `ConstEntity`, which has no writes. An `Entity` turns into one by itself, and never the other way, like `MutAnyPtr` and `ConstAnyPtr`. A parameter that only says which entity is meant, such as a parent or the source of a copy, is a `ConstEntity`. The two are plain classes that each forward to `SceneEntities`, with no base in common.
- **Nothing of the editor watches a scene.** A write notes the entity for its [world transform](#world-transforms) and tells whoever follows the component (`SceneEntities::Follow`), which is only what runs the scene, so a game pays nothing for undo and an edited scene nothing for a game. The editor changes the open scene through its `SceneEditor`, which records what it does (see [Undo](#undo)), and its panels only get a `const Scene&`.
- **What the engine writes for a scene itself**, like which entities came from an instance, is written through `SceneInternal` (`engine/scene/src/scene_internal.hpp`), whose header is private to `crimson_scene`, so nothing else can make such a write. A preview that shouldn't touch the scene is a live copy of it, as what play mode runs is.

### World transforms

Where an entity is in the world, and whether it is off because of one above it, follow from the transforms, the hierarchy and the inactive tags. They are components of their own (`derived_components.hpp`), read like any other and **always current**: there is no update to call, and drawing a scene only reads it.

```cpp
lamp.Patch<TransformComponent>([](TransformComponent& value) { value.Position.x = 4.0f; });
bulb.Get<WorldTransformComponent>().Matrix; // bulb is under lamp, and has moved with it

// The lights that are on
for (const auto [handle, light, world] : scene.View<LightComponent, WorldTransformComponent>(entt::exclude<InactiveInHierarchyComponent>).each())
```

- **A change only notes the entity.** `SceneEntities` has a `DerivedComponentUpdater`, which the registry tells about every change of the three things that matter: the transform, the parent and the inactive tag. It keeps the entities in an EnTT reactive storage, a set that fills itself. The order of children isn't announced, as no transform follows from it.
- **The first read updates them**, for the entities that were noted and what is under them, each once however often it changed. `Get`, `TryGet`, `Has` and `View` do that when they are asked for one of the two, also on a `const Scene`, and it costs one check when nothing changed.
- **Make a `View` where it is looped over.** It is current when it is made, and one that is kept while entities change is not. The loop itself may patch components, but after that it reads world transforms with `Get`, as the ones the view hands out can be old.
- **Read before a `Patch`, not in its callback.** The change is announced after the callback, so a world transform that is read in there can be old.
- **Only the scene writes them.** They have no `Describe`, so `Patch` doesn't compile for them, and scene files, copies, comparing and the Inspector never see them.
- **`ToLocal(entity, world)`** gives the `TransformComponent` that puts an entity at a world matrix under the parent it has. The caller gets it first, and then writes it like any other value, through `Patch` or the editor's `Edit`. The gizmo, `SetParent` and pasting all use it. To place several entities where one is under another, write the parents first.
- **Threads:** only the thread that made the entities may update them, which Debug builds check. Others may read a scene that nothing changes meanwhile, once that thread has read a world transform after the last change.

A camera looks along its -Z axis from its entity's position, like a light, and is either perspective (a vertical field of view) or orthographic (a size, which is half the height of the view in world units). `ComputeCameraView` (`scene_camera.hpp`) gives its view, projection and position for an aspect ratio and the entity's world matrix, with the scale left out, using the same clip space as the editor camera. `FindMainCamera` resolves the scene's main camera: the one its settings refer to (a `CameraID`, which is a `ComponentID<CameraComponent>`) while it is there and active, otherwise the first active one in hierarchy order, otherwise none.

The renderer, picking and the camera still use the C++ types directly, as they are what the components are for rather than ways to edit or save them.

`SceneRenderer` turns a scene into a frame: it gathers the active lights into `FrameLighting`, looks up every active renderer's mesh and materials by id each frame (so a reloaded mesh or a material made again shows at once), gives it an object transform, and records the passes under [Rendering](#rendering).

### Scene files

A scene is saved as a `.scene` asset: readable JSON with the entities nested the way they are in the hierarchy, and the scene's ambient light, exposure, tone mapper and main camera. `SceneAsset` has the shape of the file: `Environment` (`SceneEnvironment`), `MainCamera` and `Entities`. The live `Scene` keeps the first two as its `SceneSettings`. The asset is a data asset, saved whole, but it can't be copied or edited in place: while it is open, `AssetManager::Save(id, asset)` takes what `Scene::WriteTo` wrote, writes it to the file and then stores it, which is the only change an open scene's asset gets.

The first two are fields like any other, and `root` is the entity at the top, with the others in its `children`. The entities are not a value, so the scene has an `AssetBody` for them (`asset_builder.hpp`), the only asset with one: five functions that read and write what is under one key of the file, visit every value in it that can refer to assets, in the loaded entities and in the JSON of a scene that isn't loaded, and give ids to entities that have none. They forward to `scene_entities` (`scene_file.hpp`), which the clipboard uses too. Finding the assets in those values is left to the code that does it for every other file.

```json
{
  "version": 3,
  "environment": { "ambient": [0.05, 0.05, 0.05], "exposure": 2.5, "toneMapper": "gt7" },
  "mainCamera": "13e89c50-ba3f-4a4d-8a9a-2c6fae5a2c75",
  "root": {
    "id": "5b1f41b2-0499-456b-908a-61ea7d055488",
    "children": [
      {
        "id": "832eb400-7f79-4c6e-b137-fb0299430230",
        "name": "Floor",
        "position": [0, -0.5, 0],
        "rotation": [0, 0.7071068, 0, 0.7071068],
        "meshRenderer": { "mesh": "meshes/floor.obj", "materials": ["materials/floor.mat"] }
      },
      { "id": "939c2b44-976e-4d65-abd6-c68fabe85a90", "name": "Crate", "position": [2, 0, 0], "instance": "scenes/crate.scene" }
    ]
  }
}
```

Before version 3 a file had a list of any number of `entities` instead. Reading one puts them all under a new root, also when there is only one (`SceneEntitiesUnderRoot`): that one has a transform of its own, which a placed scene has no room for, as its place is the instance's. The new root has nothing, so every entity stays exactly where it was, in the scene and wherever it is placed. Its id follows from the first entity's, so it is the same each time the file is read, and the ids in instances of the scene follow from it, so how it is made never changes.

A rotation is a quaternion, as `[x, y, z, w]`. One that isn't of length 1 is made so when it is read, and all zeros are refused.

Every entity has an id, which stays the same across loads. The entities of a hand-written file that have none get one written into the file when it is imported, and the ids are kept in memory when that write fails, which is logged. In a file written by hand, leave the ids out, or use random ones: ids that follow a pattern, like 1, 2, 3, can give two entities of instances the same id, which is warned about. And never change a root's id, as references into its instances would then name nothing. Of two with the same id, as a merge by hand can leave, the first keeps it and the second gets a new one, with a warning. `Scene::FindEntity(id)` looks the id up in a map. As with entity ids, a reference whose guid is absent, unreadable or stale but whose path finds its asset gets that asset's guid written in when the file is imported. The engine's own scenes have their ids checked in.

The name is an inline field of a registered type, like `position`, and left out of a node that has no name. `active` is the inactive tag's key (`InlineFlag`): `"active": false` is written only while the entity is off, and an older `"active": true` reads as active. The reserved node keys are `id`, `instance` and `children`, and an inline component is read when the node has one of its keys and written when the entity has it.

`mainCamera` is the id of the entity that is the scene's main camera, and is left out while none is chosen. A file without it, as older ones are, loads as none chosen, and an id with no entity keeps its reference, so that undoing a delete makes it work again. It can be a camera inside an instance.

**Entities of an instance** have ids of their own in the scene the instance is in, so a reference can name one of them, and two instances of a scene don't share an id. An id in an instance is `instance ^ root of its scene ^ id in its file` (`InstancedEntityId`): how far the entity is from its scene's root, moved to the instance. So everything in an instance, however deep, has the id it has when its scene is open, moved by one amount. A scene without equal ids has none inside any instance of it either, and what keeps the ids in a scene keeps them in every scene that places it. The root of the other scene is the instance itself, so what names it there names the instance here. When that root is an instance too, all of them are one entity, and the ids are the same as if the last scene was placed directly. The same call turns an id back into the one in the file. So it is the same each time the scene opens, though none of these entities is saved. References are saved with these ids, so how they are made is part of the file format and never changes. Only ids written by hand can meet, which is warned about when the instance is expanded. A reference is followed with the ids of the file it is written in. So expanding an instance points the references inside it at the entities of that same instance, and leaves the ones among its own values (`InlineInFile`), which name entities of the scene it is placed in. The own values of a nested instance are written in the scene around it, and are followed with that one. A new instance starts with the values its scene's root has, whose references are to what is in it. One that names nothing in its own scene stays missing.

`CopyEntity` (`entity_copy.hpp`) copies an entity and what is under it, component by component through the registry's types, and `CopyEntityAlone` only the entity, with the id it is given. `CopyAsRoot` makes the entity the root of the entities it is copied to, which is how a scene is opened and written, and what undo keeps of a deleted entity. An instance is copied without what comes from its scene. `SceneEntities::RenewIds` is the one place entity ids are renamed, for a new scene and for copies of entities, and `RetargetOwnComponents` then points the ids that the components hold at the new ones, in the fields of any type however deep. What an instance has from its scene (`IsFromItsScene`) is left out, as its ids are of that scene's file, and is what `RetargetSceneComponents` is for. `scene_files::GiveNewIds` does both for a whole scene.

`scene_fragments` (`scene_fragment.hpp`) makes entities again with ids of their own, from entities (`Duplicate`, which copies in memory, keeps local values and puts each copy right after its original) or from text (`Write` and `Paste`, which are the clipboard). A fragment is `{ "crimson": "entities", "entities": [...] }`, the entities written like a scene's, with each one in the world space it was copied from, so that pasting under any parent keeps it where it was. Making entities renews their ids, points the references between them at the copies, and clears a reference to an entity that the scene doesn't have. A copy of an instance is expanded again, and a reference to an entity in the original instance is to the same one in the copy when both were copied. The scene's root can be copied, which pastes as an ordinary entity, but not duplicated, as nothing goes next to it. A fragment with an instance of the scene it is pasted in is refused. Text that isn't a fragment is no error, as the clipboard holds anything. `component_values` does the same for the values of one component, as `{ "crimson": "component", "type": ..., "values": {...} }` through the registered type's fields, so any component has it, and pasting adds the component if the entity lacks it. The editor's `entity_commands` run them on an entity, through the `SceneEditor`, which records what they make; `SceneEntities::Move` is the reorder, which keeps the world transform like `SetParent`.

A new scene is the template `engine/scenes/internal/SC_NewScene.scene`, which has a sun, read from its file with every entity given an id of its own (`scene_files::New`), so the template itself is never loaded.

There are no prefabs, as any scene can be used inside another one as an instance. An instance **is** the other scene's root, placed here. Its name, transform and active flag are its own and saved with it, so where the root is in its own scene doesn't matter here. A newly placed one starts with the root's transform and active flag, and the name of the file. Its other components and what is under it are copied from the other scene when the scene opens (`ExpandSceneInstances`), and can't be changed from here: `IsOwn(entity, component)` says which component is the entity's own, and `CanAddTo(entity)` whether it can get components or entities. A file that says more of an instance than its own values is warned about, and the rest is left out. A scene's root can itself be an instance, and then the scene has what the other one has, and nothing can be put in it. The other scene is loaded because an instance is a reference. There are no per-instance overrides yet (#20). A scene that would end up containing itself can't be dropped in, and one written that way by hand leaves that instance empty.

**Entities made into a scene, and an instance unpacked,** are opposites, and neither changes an id. Dragging an entity to the Assets panel writes it, with what is under it, to a new scene file named after it, with a number if the name is taken (`asset_tiles::FreePath`), and then makes the entity an instance of that scene (`entity_commands::MakeScene`). The file comes first, as its id comes from there, and a file that can't be made leaves the open scene as it was. In the file the entity is the root, at position zero and without a name, so it is called what the file is (`SceneOfEntity`), while the instance keeps its own name and transform and nothing moves. A reference from inside to something outside can't be in the file, so it is empty there and in the instance, with a warning. An instance, what is inside one, and the scene's root are refused, as is a name no file can have. **Unpack**, in an instance's menu, makes what its scene has the open scene's own, one level at a time: a nested instance stays one, and an instance of a scene whose root is an instance becomes one of that scene. A model's instance can be unpacked too. Later changes to the scene no longer reach the unpacked entities.

The scene of a `.gltf` or `.glb` model is used the same way, as an instance (see [glTF models](#gltf-models)). It is made by the import of its file, so it is read-only: it doesn't open in the editor (only a project file that is the asset itself does, `CanSave`), and it can't be extracted, as Extract is for sub-assets. It is changed by wrapping it in a scene of your own, with the model as an instance in it, and overrides of its entities come with #20, under the epic #188. Its entities keep their ids across imports, so that overrides can find them.

Each component is a key of its entity, by its type's id, with its fields by their keys. A field the file doesn't have gets its default. The transform is a component like the others, but is inline (`InlineInFile`), which puts its fields among the node's own keys (`position`, `rotation`, `scale`). The ids of components can't be one of those keys, or `id`, `instance` or `children`. A component whose type isn't registered, such as one from a script that isn't loaded, is kept as it was: on the entity in `UnknownComponents`, and written back the same when the scene is saved. A scene is read when it is loaded, so a component that is registered before then is read as registered. When a referenced asset moves, the references in the registered components are updated, also in the files of scenes that aren't loaded.

Hand-written references can be plain paths. Saving writes both the id and the path, and an empty material slot stays empty in the file and draws the default material. A reference that can't be found is logged, and is gone once the scene is saved again. A file that can't be read, including one from a newer version, imports as nothing and opens no scene at all, so that saving can't overwrite it. That goes for a value of the wrong JSON type too, like text where a number belongs. A key at the top of the file that isn't known is warned about, as it is lost when the scene is saved. One inside a component is lost without a warning.

## Running a scene

A `Game` (`crimson/runtime/game.hpp`) runs a `Scene` from Play to Stop. A running game has one scene. Loading another while it runs places it under an entity with `CreateSceneInstance`, as the editor does, and unloading it is destroying that entity, so placed and loaded scenes behave the same. `RunFrame(seconds)` is all that drives it: it has no window, input or clock, so a game's own loop and play mode (#35) use it alike.

**What a game starts from** is made by `OpenGameScene` (`crimson/runtime/game_scene.hpp`), in play mode and in a game without the editor alike: an empty entity at the top, where the engine's scope is, and the scenes it is given under it, each under the one before, so that a scene can have a scope of its own on its top entity. They are copies of open scenes, with the same ids, names and references, and placed scenes expanded, so what runs is what is open, saved or not. The settings are the last scene's. `AddInput` gives it its input ([Input actions](#input-actions)), and `AddPhysics` its physics ([Physics](#physics)).

```cpp
// A component and two services
struct BulletComponent { glm::vec3 Speed{ 0.0f, 0.0f, -20.0f }; };
struct Score { int Gone = 0; };
struct Levels { SceneID Next; Entity Current; };

void Describe(ComponentBuilder<BulletComponent>& bullet) { bullet.Named("bullet", "Bullet").Field("speed", &BulletComponent::Speed); }
void Describe(TypeBuilder<Score>& score) { score.Named("Score"); } // what an error calls it
void Describe(TypeBuilder<Levels>& levels) { levels.Named("Levels"); }

// Systems
void MoveBullets(ScenePart& scene, const Time& time)
{
    for (const auto [bullet, flight, transform] : scene.Each<BulletComponent, TransformComponent>())
    {
        if (transform.Position.z < -100.0f)
            scene.DestroyEntity(bullet);
        else
            bullet.Patch<TransformComponent>([&](TransformComponent& value) { value.Position += flight.Speed * time.Delta; });
    }
}

void CountBullets(const Changes<BulletComponent>& bullets, Score& score)
{
    score.Gone += static_cast<int>(bullets.Removed().size());
}

void StreamLevels(ScenePart& scene, AssetManager& assets, Levels& levels)
{
    if (!levels.Next)
        return;

    if (levels.Current)
        scene.DestroyEntity(levels.Current);

    assets.Load(levels.Next);
    levels.Current = CreateSceneInstance(levels.Next, scene.Top(), assets, {});
    levels.Next = {};
}

inline const System kStreamLevels{ "StreamLevels", Stage::PreUpdate, StreamLevels };
inline const System kMoveBullets{ "MoveBullets", Stage::Fixed, MoveBullets };
inline const System kCountBullets{ "CountBullets", Stage::Update, CountBullets };

// Play
Game game(scene);
game.Engine().LendService(assets);      // someone else's, which outlives the game
game.Engine().AddSystem(kMoveBullets);  // for the whole scene

const Entity gameplay = CreateSceneInstance(gameplayScene, scene.GetRoot(), assets, {});
Scope& scope = game.AddScope(gameplay);
scope.AddService<Score>();
scope.AddService<Levels>().Next = cave;
scope.AddSystem(kStreamLevels);
scope.AddSystem(kCountBullets);         // only what is under gameplay

while (running)
    game.RunFrame(secondsSinceLastFrame);
```

`tests/runtime/test_streaming.cpp` runs this one.

### Scopes

A `Scope` has **services**, which are objects found by their type, and **systems**, which are functions that run. The engine's is at the scene's root and lives as long as the `Game`. Any other is for an entity and what is under it (`AddScope`), and goes away with that entity. An entity has at most one, but a scene can have several. The usual way is one on the top entity of a placed scene.

- **A scope is above another** when its entity is. `FindService` looks in the scope and then in those above it, so the nearest one wins, and scopes next to each other can't see each other's. Which systems run is worked out when a stage begins, and what services they get is looked up at each call, so both follow a scope that is moved. A system that misses a service then is logged once and waits until it is found.
- **The end:** when a scope's entity is destroyed, its systems stop, and then its services go, the last added first. A scope further down goes before the ones above it. If a system does this while it runs, the services stay until the stage is over, as the system still has references to them. A service can't use the scene in its destructor.
- **`AddService<T>`** makes one that the scope owns, unless it has one of the type, and `LendService` takes someone else's. A service needs a `Describe` with its name. The engine's scope has the `Time` and the `Game`. A type made at runtime works too, as services are found by `TypeInfo`.
- **Nothing of this is in the scene.** The `Game` has a `ScopeTree`, private to the library, with each entity's nearest scope and each scope's list of entities, which it keeps right by following the hierarchy.

### Systems

A `System` is a constant made from a name, a `Stage` and a function. The function's parameters say what it needs, always by reference, and one that isn't allowed doesn't compile:

| Parameter | What it gets |
|:----------|:-------------|
| `ScenePart&` | what is at and under the scope's entity, in the scopes further down too. The engine's is everything. A `const` one gives only `ConstEntity`. An `Entity` knows the whole scene, so a system finds, creates, moves and destroys through its part. |
| `const Changes<T>&` | what is new of a component in that part since the system last ran, as `ConstEntity`. `ScenePart::GetEntity` gives one to be written. |
| any other described type | the service of that type. A missing one is an error when the system is turned on, which says what is missing, and `AddSystem` returns false. |

- **Which system it is, is the address of the constant,** so it can't be copied. If a scope above has the same one on, that covers the scopes under it, and it runs once for all of them, with the services of the scope above. This is worked out when a stage begins. If a system moves something to another scope, one that runs after it in the same stage can go through that twice, or not at all. From the next stage on it is right again, and `Changes` are right all along.
- **`Each` may create and destroy** any entity of the part, at once. It goes through the entities there were when the loop began, each at most once, and leaves out one that is gone, lost a component or got an excluded one by its turn. The derived components are current when the loop begins, so a loop that patches transforms reads world transforms with `Get`. After anything was destroyed, the loop may not use the component references it has, not even another entity's: EnTT moves another entity's component into the gap. Copy what is needed after that, or get it again with `Get`.
- **A system that keeps a service in step with the scene is turned on where the service is.** So `AddPhysics` turns `StepPhysics` on in the engine's scope, where `Physics` is. If a level turned it on, unloading the level would stop it before it hears of the bodies that went, and they would stay.
- **`SystemRegistry`** lists systems by name, for scripts to turn one on (#36). C++ doesn't need it.

### Changes

`Changes<T>` has three lists: `Removed()`, `Added()` and `Changed()`. Each system sees everything once, however rarely it runs, and also what it wrote itself, the next time.

| Since the last run | It is in |
|:-------------------|:---------|
| added, then changed | `Added` |
| added, then removed | nothing |
| changed, then removed | `Removed` |
| removed, then added again | `Removed` and `Added`, so go through `Removed` first |
| changed five times | `Changed`, once |

- **`Removed` has only handles,** as the entity may be gone. They are keys to find what was kept for it, and an entity that got the same slot has another one.
- **Coming into the system's part is added, and leaving it is removed,** also when the entity only moved. The first run has all there are as added.
- **The derived components work too.** `Changes<WorldTransformComponent>` has a body whose parent moved, and `Changes<InactiveInHierarchyComponent>` what was switched off and on. `RelationshipComponent` doesn't.
- A `ChangeTracker` notes this, one for each system and component, which all scopes with the system share. So a write costs the same with one scope as with a thousand, and a component that no system asks about costs nothing. After the last scope with the system is gone, its trackers go when the next stage begins.

### A frame

`RunFrame` runs `PreUpdate`, then `PreFixed`, `Fixed` and `PostFixed` once for each step that is due, which can be none, then `Update` and `PostUpdate`. In a stage, a scope's systems run in the order they were added, before those of the scopes under it.

- **`Time`** is what this run covers: the step in a fixed stage and the frame in another. `StepFraction` is how far the frame is into the next step, to draw between two of them.
- **`GameTiming`** sets the step (1/60 s) and the longest a frame counts as (0.25 s), so that a slow frame doesn't cause so many steps that the next one is slow too.

### Input actions

A game asks what the player does, such as jumping, and not which key is down. The project's actions are plain data in `ProjectSettings` (`InputActions`, `crimson/scene/project/input_actions.hpp`), edited on the Input page of the Project Settings, which is the only place that defines them. They are in **action maps**, which are on and off as a whole. A new project has one map, Gameplay, with Move, Look, Jump and Grab, whose ids are the same in every project (`default_actions`).

| Kind | C++ | Gives |
|:-----|:----|:------|
| Button | `InputButton` | `Pressed`, `Held` and `Released` |
| Axis | `InputAxis` | -1 to 1 |
| Direction | `InputDirection` | a `glm::vec2` no longer than 1, right and up are positive |
| Motion | `InputMotion` | how many degrees to turn in this frame, the same for a mouse and a stick at any frame rate |

An action has its own bindings for keyboard and mouse and for a gamepad. A binding is a control and the part of the action it pushes, like W and Up. A key is bound by its position, so W, A, S and D stay next to each other on every layout, and the Input page shows what the layout in use has printed there. `input_actions::Apply` puts what a player changed (`PlayerBindings`) in place of the project's, for each device on its own. A component refers to an action with a field of one of these types, which holds only the id, so it survives renaming the action.

Systems ask the `InputService` (`crimson/runtime/input_service.hpp`), a service of the engine's scope:

```cpp
struct Walker
{
    InputDirection Move = default_actions::kMove;
    InputButton Jump = default_actions::kJump;
};

void Walk(ScenePart& scene, const InputService& input)
{
    for (const auto [entity, walker] : scene.Each<Walker>())
    {
        const glm::vec2 direction = input.Value(walker.Move);
        const bool jumps = input.Pressed(walker.Jump);
        // ...
    }
}
```

- **The same in every stage.** `AddInput` adds the service and three systems that tell it where the frame is, before any other system of the engine's scope. An action has a reading for the frame's stages and one for the fixed ones. A fixed step gets what came since the step before: a press is seen once however many steps a frame has, a frame without a step loses none, and a motion adds up.
- **Focus.** `Focus(maps)` gives an `InputFocus`, and while it lives exactly those maps are on, from the next frame. The newest one that lives counts, whatever order they are let go in, and without any the maps with **On at Start** are on. So a menu holds one while it is open. It doesn't point back to the service, so a component can have it, though the scene outlives the game.
- **A map that turns on or off.** A button that was already held does nothing until it is pressed again, while a direction follows its keys at once, so walking goes on after a menu. A held button of a map that turns off is released.
- **The device.** All of them work at the same time. `Device` is the one that was used last, and `ButtonName` is what an action has on it, like "Space", "A" or "Cross", with the keys as the layout in use has them, for which the service has the game's window. Only what is shown to the player should depend on it.

### Physics

[Jolt Physics](https://github.com/jrouwe/JoltPhysics) does the simulation. It is made for games, uses several threads, and is light to build. `AddPhysics` (`crimson/physics/physics.hpp`) gives the engine's scope the service `Physics` and the systems that keep it in step with the scene. What a body is, is said by two components:

| Component | What it says |
|:----------|:-------------|
| `ColliderComponent` | a shape, what it is made of (a `PhysicsMaterial`, a `.physmat` file with friction and bounciness) and its collision layer. On its own it stands still, and others rest on it. It follows its entity when that moves, without pushing. |
| `RigidBodyComponent` | the entity moves as one, with all the colliders at and under it, down to the next rigid body. A dynamic one is moved by physics, and a kinematic one by the game in the fixed stages, which pushes what is in its way. |

```cpp
struct Thruster { float Force = 20.0f; };

void Describe(ComponentBuilder<Thruster>& thruster) { thruster.Named("thruster", "Thruster").Field("force", &Thruster::Force); }

void Thrust(ScenePart& scene, Physics& physics)
{
    for (const auto [entity, thruster] : scene.Each<Thruster>())
        physics.AddForce(entity, { 0.0f, thruster.Force, 0.0f });
}

inline const System kThrust{ "Thrust", Stage::Fixed, Thrust };
```

| Stage | System | What it does |
|:------|:-------|:-------------|
| PreFixed | `kRestorePoses` | puts the exact poses back into the transforms |
| Fixed | the game's | reads exact poses, adds forces, and moves kinematic bodies by their transforms or their parents |
| PostFixed | `kStepPhysics` | takes in the components, where the game put the kinematic bodies and what it asked for, makes the step and writes the exact poses |
| Update | `kShowPoses` | writes the poses between the last two steps, by `Time::StepFraction`, so movement is smooth at any frame rate |
| PostUpdate | `kHoldPoses` | the same again, for a dynamic body whose parent moved in this frame |

The step is in PostFixed as the engine's systems run before the game's in a stage: in Fixed, each force would count one step late. What is drawn is up to one step behind the simulation.

- **Who writes a transform.** One side has the position and rotation of an entity at a time. Everyone reads them at any time: in the fixed stages they are exact, and in the others smooth.
  - **Without a rigid body** it is the game's, always.
  - **A dynamic body** is physics', from its first step on. Code moves it through `Physics`, with forces, impulses and velocities.
  - **A kinematic body** is the game's in the fixed stages, through its transform or its parent. The step takes it there and pushes what is in the way. In the other stages physics draws it between the steps. So a lift is moved by writing its transform in Fixed.
  - **`Teleport` and `SetRotation`** work for both kinds, in any stage and at once. `Teleport` jumps without pushing what is between. What is under the entity jumps along by the same movement, at any depth, so a player keeps what is in its hand and a metro its doors, and it can be let go or put elsewhere right after it. Only a dynamic body stays where it is, with all that is under that. `SetRotation` only turns the body, and its movement goes on, so a player is turned smoothly in Update. A kinematic body that turns with it does that in the step, so what a player holds pushes what it swings into. To turn at once without that, `Teleport` with a rotation.
  - **What is written at another time** is put back, with one error for each body that names it.
- **Moving things in the frame's stages.** A vehicle needs a kinematic rigid body to be drawn smoothly: without one it is drawn where the last step left it, and so is what is under it. What is placed relative to something that moves, like a crate in a hand, is placed in Fixed, as in Update the other is seen up to a step behind.
- **Parents.** A kinematic body, and a collider without a body, follow their parent, so the door of a metro needs no code to go along, and opens by its own transform. A dynamic body's place is in the world, so a parent that moves doesn't take it along. A kinematic body that gets another parent outside the fixed stages stays where the last step left it, and follows the new one from the next step on. Physics never changes a body's scale. A collider with a scale of 0 is left out (see Meshes below), so a dynamic body that is scaled to 0 has none and falls. To hide something, switch the entity off.
- **Spawning.** Components, parents and pushes count in the next step, so what a system makes can get its parts, its place and its push in any order. The getters have what was asked for counted in, and never change anything. Velocity stays when the components change, except that a body that becomes kinematic stops. One that is let go, so becomes dynamic, goes on from where it was at the last step, with its speed. To let it go somewhere else, `Teleport` it.
- **The `Center` of a collider** moves a box, sphere or capsule away from the entity's origin, and turns and scales with the entity. So a character's origin can be at its feet. A mesh has its own place, so it has none. More shapes in one body are colliders on children.
- **The center of mass** is worked out from the shapes, and isn't the entity's origin when they aren't around that. Forces, impulses and velocities are at the center of mass, so an impulse of mass times velocity gives that velocity. For a body that spins, `GetVelocityAt` with the entity's position is how fast the origin moves. Poses and `Teleport` are the origin's. Between two steps the origin is drawn on a straight line, which for a fast spin around a center that is far away is a few millimetres off its arc.
- **Meshes** are exact on what physics doesn't move, and the convex hull of the mesh on a dynamic body, as two exact ones can't be solved well. An exact one is solid from the side its triangles face. A mesh that isn't loaded, or a scale of 0, leaves the collider out, with an error that names the entity.
- **Collision layers** are in the project's settings (`PhysicsSettings`, `crimson/scene/project/physics_settings.hpp`), with gravity and which pairs ignore each other. There are up to 30, as a body keeps those of all its colliders as bits of one number. The parts of a body can be in different ones, and each pair of parts is checked. A layer that is gone counts as Default, which every project has.
- **`Fast`** checks a body's whole way in each step, so that a bullet doesn't pass a thin wall.
- **Rest.** A body that lies still sleeps: it costs nothing and its transform isn't written. It wakes when what it rests on is moved, changed or removed.
- **Threads.** Jolt's own threads run during the step only. They run Jolt and our filters, which read what physics copied from the components, and never the scene, an asset or the log.

## Types

Every component, asset type and importer, and every value that is a field of one, has one `TypeInfo` (`types/type_info.hpp`), and a `const TypeInfo*` is the one runtime identity of a type: ids of assets, fields, meta files, stores and plugins all hold or compare that pointer, and there is no other tag, key or enum for a type. It says what a type is once, and reading, writing, comparing, searching and drawing all go by it.

**A value has one of 16 kinds** (`ValueKind`), and each thing that is done with values is one `switch` over them:

| Kind | C++ |
|:-----|:----|
| `Bool`, `Int`, `Float`, `Vec3`, `Vec4`, `Color`, `String` | `bool`, `int32_t`, `float`, `glm::vec3`, `glm::vec4`, `Color` (linear RGB, as distinct from a vector), `std::string` |
| `Rotation` | `glm::quat`. One that nothing was given is the identity (`GLM_FORCE_CTOR_INIT`). It is saved as `[x, y, z, w]`, and the Inspector shows it as [angles](#rotations-in-the-inspector). |
| `Enum` | an enum with `EnumNames<E>`, which lists its keys and labels next to it. It is saved as the key. |
| `Asset` | `TypedAssetID<T>`, the id of an asset of one type |
| `Entity` | `EntityID`, the saved id of an entity, and `ComponentID<T>`, the same for one that has to have the component |
| `Action` | `TypedActionID<K>`, the id of one of the project's [input actions](#input-actions) of one kind, such as `InputButton`. The Inspector offers the actions of that kind. |
| `Layer` | `CollisionLayerID`, the id of one of the project's [collision layers](#physics) |
| `List` | `std::vector<V>` |
| `Map` | `std::map<std::string, V>` and `std::unordered_map<std::string, V>`, saved in the order of the keys |
| `Struct` | a type with fields, each of which is again any of these |

| To | Read |
|:---|:-----|
| read a value from JSON, or write one | `ReadValue` and `WriteValue` (`assets/src/value_json.cpp`), and `documents` for a whole file |
| find the assets a value refers to | `ForEachReference`, and `WalkValueReferences` in the JSON of one that isn't loaded |
| compare two, or visit what is in one | `Equal` and `ForEachSingle` (`types/type_info.hpp`) |
| draw one in the Inspector | `DrawValue` (`editor/core/src/panels/component_fields.cpp`) |

A `switch` that leaves a kind out fails the build, as it does for every enum (`-Werror=switch`, and `/we4062` with MSVC), so a new kind can't be forgotten in one of them. An enum, the id of an asset, an entity or an action, a list and a map are each many C++ types, so a `TypeInfo` has the few functions that reach one (`EnumAccess`, `AssetIdAccess`, `EntityIdAccess`, `ActionIdAccess`, `ListAccess`, `MapAccess`), and `ObjectOps` to make, copy and assign a whole object.

**Declaring.** A type is described by one function next to it, `Describe`, which takes the builder of what the type is, and having one is what marks the type. A struct that is only a value needs its fields:

```cpp
struct WeaponStats
{
    float Damage = 10.0f;
    TextureID Icon;
};

void Describe(TypeBuilder<WeaponStats>& stats)
{
    stats.Field("damage", &WeaponStats::Damage).Range(0.0f, 500.0f)
        .Field("icon", &WeaponStats::Icon);
}
```

It can then be a member of a component, an asset, a list or another struct, and is saved, drawn, undone and searched for assets with them. It isn't registered, as it is found through the field.

- **One builder for each thing a type can be:** `TypeBuilder` (a value), `ComponentBuilder` (scene), `AssetBuilder` and `ImporterBuilder` (assets). A type has one of them, and only what a `TypeBuilder` describes can be a field.
- **Where it is declared matters:** right after the type, in a header that includes the builder, for every file that uses the type to see it. A file that doesn't sees an unmarked type.
- **The key is what files call a field**, so it doesn't change once something was saved with it. The editor's label is made from it ("innerCone" is shown as "Inner Cone"), and `Label` gives another.
- **What follows a `Field` is about that field**, and only for the editor: `Label`, `Tooltip`, `Range`, `Speed`, `Uniform` (change a vector's axes together), `NotResettable` and `VisibleIf` (only shown with the right other values). One that doesn't fit the field's kind asserts. `Icon` and `Color` are about the type. All of these are `FieldHints` and `TypeHints` (`hints.hpp`), which a build without the editor doesn't have. The calls are there in every build, so a type is described once.
- **An id is for what a file names by it:** a component, an asset and an importer have an id and a name. A value has at most a name, for logs.

**The registry is a catalog,** not the owner of C++ types. `TypeOf<T>()` gives a type's `TypeInfo`: made on first use, never freed, and the same one in every registry. `Register<T>()` lists a type for a project, or gives null with an error if its id is empty, taken or a key of a scene node. `Find(id)` and `Types()` see only what is listed. `Retire(type)` takes a type back (a reloaded script): nothing finds it, the data of it in files shows as unknown, and `Version()` changes, which is how the asset manager notices. A pointer to it stays valid, and registering the same id again revives the same `TypeInfo`. A `ProjectRuntime` (`project/project_runtime.hpp`) owns the registry of a project and, built from it, the project's `AssetManager`: the native types are registered when it is made (`RegisterNativeTypes`), and one that is registered later is known to the manager from the next call that loads, looks at the folder or imports.

**A role is what a type is besides a value.** `types` has only the empty `TypeRole`, and a `TypeInfo` has at most one. The library above derives what only its types have from it, and gives it back with one function, which is null for any other type:

| Role | Given by | What it has |
|:-----|:---------|:------------|
| `ComponentInfo` | `ComponentOf(type)`, listed by `Components(types)` | how an entity gets, changes and loses one (see [Components](#components)) |
| `AssetTypeInfo` | `AssetOf(type)`, listed by `AssetTypes(types)` | how its assets are stored, and for a **data asset**, which is saved whole in a file of its own like a material or a scene, its extension, how the file is read, the `Upgrades` of [older files](#versions-of-asset-files), a `Check` that can refuse or fix what was read, what a new one starts as (`Creatable`), and for a scene its `AssetBody` |
| `ImporterInfo` | `ImporterOf(type)`, listed by `Importers(types)` | the extensions it reads, the type it `Produces`, its `SubAssets`, the text of a new source file (a shader's), and a `Version` to raise when what it makes of the same file and settings changes |

An importer is a class with `bool Import(ImportSource&, ImportOutputs&) const`. Its members are its **import settings**, declared as its fields: they are stored in the source's `.meta`, read into the class when the source is imported, and drawn by the Inspector under "Import Settings". `SubAssets<A>(key, &T::member)` declares a type of sub-asset it can make, and with it the field, a map from the name of an output to the asset used in place of it.

**Types made at runtime** have no C++ type, like those a script will define. The registry owns their `TypeInfo` (`RegisterRuntimeType`), and `RuntimeStructBuilder` gives it fields, each with a function that finds its value in an object, wherever that is. Whoever makes the type says how an object is made and copied, and gives it a role if it has one. Everything then goes through the same functions as for a C++ type. A field of a component, an asset or an importer is refused, as it is for a C++ type. A script's own handle to a component is a type of the kind `Entity`, whose `EntityId` has the functions that get and set the id in it, and says in `Refers` which component it is to, one of a script or of C++. That is null for any entity. `tests/support/script_types.hpp` does this the way a script engine would, with every value behind a pointer and a list class of its own.

**Pointers to values that have a type.** Where code doesn't know the type, it holds a pointer that says it. No API of assets, scene or the editor core has a `void*`, and in `types` they are for finding a field's value and for what makes and frees objects:

- `ConstAnyPtr` and `MutAnyPtr` are a `TypeInfo*` and an address, made only from a pointer to a described type (null makes an empty one), so a pointer's type can't be wrong when it is made. A mutable one becomes a const one, never the other way. `TryAs<T>()` gives a `T*` that is null if the type isn't `T`, and `As<T>()` a `T&` that ends the program, in every build, if it isn't. `FieldInfo::In(owner)` gives a field's value, and logs and gives an empty pointer for an owner of another type.
- `AnyValue` owns one value of a type: made with `Of(value)`, `New(type)` or `CopyOf(pointer)`, looked at with `View()`, changed through `Patch(fn)` that gets a `MutAnyPtr`, and copied only if the type can be (otherwise the copy logs and is empty). It keeps what frees the object with it, so it can hold one that a script engine made. The stores, import outputs, the edit history and the Inspector's copies are made of these.
- Changing something erased goes through a `Patch`, which hands the callback a `MutAnyPtr` for the call. A pointer that is kept is a const one.
- **A value that holds an asset is set by `SetAsset(value, id, database)`** (`asset_fields.hpp`), which looks up the asset's type and refuses one of another type. An empty id empties it.
- `ErasedAccess` (`erased_access.hpp`) is the only way to a raw object, for the types library and for what makes types at runtime. Nothing else includes it.

**Names.** A name says what it holds: `Typed...` carries in its own type what it refers to (`TypedAssetID<T>`, `TypedActionID<K>`), `Any...` is erased and says its type at runtime (`AnyValue`, `ConstAnyPtr`), and the bare name is one thing of a known type. `ComponentID<T>` isn't `Typed...`, as it isn't an entity's id with a type: an entity has many components, and it names one of them. An **Id** is what files and records name something by (`AssetID`, `EntityID`, a type's `Id`), a **Key** is a name inside one object (a field's key), a **Type** is a `TypeInfo`, a **Handle** is a renderer's index to a GPU resource and has no way back from a raw number, a **Ptr** is a pointer that is checked, and a **Value** is data held by value. The same goes for asking a type of an id: `TryAs<T>(id)` is for an id that comes from outside (a picker, a drop, a file read by path) and gives nothing for another type, and `As<T>(id)` is for an id that is known to be a `T`: it gives an empty id for one that is empty or unknown, and logs and aborts for an asset of another type.

`EntityID`, `ActionID` and `CollisionLayerID` are each a `PersistentID<Tag>` with a tag of its own (`types/persistent_id.hpp`), so they share their code and one is never taken for another.

The engine's own types are the asset types `Texture`, `Mesh`, `Shader`, `Material`, `PhysicsMaterial` and `SceneAsset` (the only one with an `Asset` suffix, as it is the only one with a live twin, `Scene`), the importers `TextureImporter`, `ObjImporter`, `GltfImporter` and `ShaderImporter`, and the native components, each described by the file that has it and listed by `RegisterNativeTypes` (`scene/native_types.hpp`). `Material`, `PhysicsMaterial` and `SceneAsset` are data assets (`.mat`, `.physmat`, `.scene`); an image, a model and a shader are imported (a `.glb` makes a `SceneAsset` too), so a `Texture` carries what it was imported as (`Srgb`, `Mips`) and not its settings, which are the importer's and are kept by the manager.

## Asset pipeline

Assets are plain data in memory. `AssetManager` finds the assets of the project and of the engine when it opens, imports only the sources that are new or changed then, for what they make, without keeping it, loads one into memory when it is loaded (with what it refers to: opening a scene loads its meshes, their materials and those materials' shaders and textures), and again when one of its files changes, and knows nothing of the GPU. Nothing else loads, drawing included. `GpuAssets` makes the GPU copy of each asset that is drawn, and is the only code that creates or destroys the GPU resources of assets. What changed goes from the first to the second as sets of ids, which each reader takes at its own pace (`ReadChanges`), once a frame, and nothing is pushed through callbacks.

```mermaid
flowchart TD
    PR[ProjectRuntime] --> TR[TypeRegistry]
    PR --> AM[AssetManager]
    AM --> DB[AssetDatabase]
    AM --> Cache[ImportCache]
    AM --> St["AssetStore of each type"]
    AM -->|types| TR
    GA[GpuAssets] -->|ReadChanges, Find| AM
    GA --> Res[GpuResourceManager]
    SR[SceneRenderer] -->|Get| GA
    Ed[Editor panels] -->|read| AM
    Ed -->|Edit, EditSettings, file operations| AE[AssetEditor]
    AE -->|Patch, PatchSettings, Reimport| AM
```

| Piece | Its one job | Depends on |
|:------|:------------|:-----------|
| `TypeInfo`, listed by the `TypeRegistry` (`ProjectRuntime::Types()`) | what every component, asset type and importer is: its fields, its role, and its icon and color in the editor | nothing of assets |
| `AssetDatabase` (`AssetManager::Database()`) | which assets exist, where, and of what type: the records, the path index, the file types (looked up in the registry when asked), sub-assets, the engine's renames, the missing references and the `.meta` files | `asset_id`, `asset_types`, `meta_file` and the engine's resources |
| Values (`value_json.hpp`) | read and write a value as JSON by its kind, and find the assets it refers to | the types, the database for references |
| File upgrades (`file_upgrades.hpp`, private) | bring the JSON of an older file to the newest version of its type, which is the only code that looks at a version | the type's `Upgrades` |
| Documents (`asset_references.hpp`) | read, write and walk a whole file or the settings of a `.meta`: its fields and what else it holds, its references and ids | the values, the database, the file upgrades |
| `AssetStore`, `TypedAssetStore<T>` (`asset_store.hpp`) | the assets of one type, by id, made by the type's registration, and the log of what changed in them | the asset's own type |
| `ImportSource`, `ImportOutputs` (`import_source.hpp`) | what an import reads (its file, other files as dependencies, the import cache, the database), and what it makes | the cache |
| `AssetManager` | imports, keeps and saves the assets, and keeps what changed | all of the above |
| `GpuAssets` (`crimson/assets/gpu/`) | the GPU copy of each shader, texture, material and mesh, as a `GpuCache` of each | `AssetManager`, `GpuResourceManager` |

### Versions of asset files

What a data asset's file says can change, like the rotations of a scene, which were angles in degrees before version 2. Its type lists the steps that make an older file the newest version, each a function that changes the JSON from one version to the next:

```cpp
scene.Named("Scene", "Scene").File(".scene").Upgrades({ SceneRotationToQuaternion, SceneEntitiesUnderRoot })
```

- **The newest version is the number of steps + 1.** It is written at the top of the file, as `"version"`, which no field can be called. A file without one is version 1. A type without steps, like a material, doesn't write it.
- **The steps run before anything else looks at the file:** loading it, filling in ids, and updating references in files that aren't loaded. The rest of the code only knows the newest form, so no other code asks for a version.
- **A file from a newer version is refused** and left as it is, and so is one that a step fails on. The log names it.
- **An upgraded file is written the next time it is saved.** Opening it doesn't make it unsaved, and the log says that it is an older one. It is also written when it gets missing ids or a reference in it moved.

To change what the files of a type say:
1. Write the step, and add it at the end of the type's `Upgrades`. The scene's are in `engine/scene/src/scene_upgrades.cpp`.
2. Go by the keys as they are in the version before, and by no registered type, as those will change again and the step won't. Leave a value that isn't what it should be, for reading the file to refuse.
3. Convert the files in the repository, the engine's and the Demo's.
4. Test that an older file is read as what it was.

The clipboard has no version, so entities that an older editor copied may not paste, which is logged. `project.crimson` isn't an asset, and checks its version itself.

### Importing

A file's extension says what reads it, looked up in the registry when it is needed: the extension of a data asset belongs to its type, and the others to an importer, and the first to claim one has it (a later one is refused with an error). A file that no importer reads yet is kept as one that isn't imported, and when an importer for its extension is registered later only those files become assets. Taking a type back drops what it made and its files wait again; the same file has the same id when it is back, as the `.meta` stays.

- **A data asset** is read from its file by its fields, `Check` is run on it, and it is the asset: it is saved whole, to the same file. Material and `SceneAsset` are such.
- **An imported asset** is read by its importer, which is made from the settings in the source's `.meta` (read by the fields of the importer's class), and calls `outputs.Main(asset)` and `outputs.Sub(name, asset)`. An output of a type the importer didn't declare is dropped with an error. The settings are kept once, as a typed `AnyValue` on the source's record in the database (`AssetInfo::Settings`), equal to the `.meta` and to what the asset was imported with, and a pending edit of them is the editor's draft and not the manager's: a `Texture` has no settings, `FindSettings<TextureImporter>(id)` has them, and no store holds them.
- **What is changed** is the asset itself for a data asset (`Patch`), and for an imported one the settings it is imported with (`PatchSettings`), which is an **Apply**: it writes them to the `.meta` and imports the source again, so settings are never unsaved. An imported asset itself is made again from its source, so it can't be patched, and neither can an engine asset or a sub-asset (`CanPatch`).
- A source's import reads what else it needs through `ImportSource`: `Read()` its own file, `Read(path)` another file as a dependency, `Database()` to find assets by path. Every file read that way is recorded with a hash of what it held, also when it wasn't there, as making it changes the result. The manager keeps each asset's files with their times (`AssetRecord`), and `ReimportChanged` imports again the assets whose files changed, appeared or vanished, in path order. The ones it is told to keep are left as they are, with a warning, and returned apart from the ones that were imported (`ChangedAssets`). The editor calls it twice a second, and keeps what has unsaved edits (see [Undo](#undo)).

An import that fails is logged once, keeps the last version that imported, and isn't tried again until a file it read changes.

Opening a project, and **Refresh**, import only the project's sources that are new or changed, without loading anything: what they make besides their asset has to be known for the Assets panel and for references to it, and nothing of it is kept in memory. Each import of a source leaves a stamp in the import cache (`imports/`), keyed by the source's id alone. It holds the hash of what the import ran with (importer, version, tools and all the settings), the hash of the source's own file, the other files it read relative to the source's folder, each with a hash of its contents, and the entries it used. A source whose stamp doesn't hold (no `.meta` yet, a changed file or `.mtl`, other settings, a newer importer or tools) is imported, and its `.meta` gets what it made; one with a stamp that holds is left alone. Once looked at, a source is looked at again only when the time of a file it read changes. Loading it later reads what the import made from the cache. Stamps aren't counted in `ImportCache::Stats`, which are of what importers made.

`FindCached` and `StoreCached` are the `ImportCache`: `ImportSource` builds a key from everything that decides the result, and the cache keeps the bytes an import made under it. The key is a hash of the importer's version and tools, the import's settings **apart from the rows that replace sub-assets** (`ImporterInfo::CachedSettings`, which leaves out each `SubAssetKind::Field`), the source's contents, and the current hash of every file the entry was made from, each by its path relative to the source's folder (and not where the asset is, so renaming or moving an asset whose files still resolve to the same contents finds the same entry, switching a setting back does too, and identical copies share one). Which files an entry was made from comes from the asset's last stamp, so the first import of an asset with no stamp (a copy, or after the cache folder was deleted) misses for a kind that reads other files, and then writes the entry under the key it will be found by. A file that changed, or appears where there was none, is another key, so a hit is valid as it is.

Each `ImportCache` has its own memory, for as long as it lives, and its own folder, `<folder>/<kind>/`, which everything it stores is written to. The files have a checksummed header, are written to a temporary file of their own and renamed, and one that is broken or old is a miss. A hit that reads a file from the folder sets the file's date to now. The manager chooses the folder: `.crimson/cache/` in the project's data folder for what comes from the project, and the user cache folder for the engine's own assets, as every project uses them, which have stamps there too.

Opening a project sweeps its cache: every entry that a stamp of the project's sources lists is kept, whatever its age, and any other file in the folder (an entry nothing uses any more, the stamp of an asset that is gone) is deleted once it has gone 30 days without a hit. The engine's cache has no sources to go by, so it follows the age rule alone, when the editor starts.

Shaders use it, as glslang and SPIRV-Tools take most of the time of opening a project. The key is the one above, with the compilers' versions (`ImporterInfo::Tools`) and the shader format (the importer's version, bumped with the pins of glslang and SPIRV-Tools). The entry holds the stages and their interface SPIR-V, and every include the compile read is a dependency, with an engine header also depending on the shader's folder not having a file of that name. Annotations aren't stored, so the warnings about ones that can't be understood show up every time.

Textures, meshes and models use it too, with the key of `FindCached(kind, contents)`. The rows of sub-assets are read by the importer that makes the scene (glTF) or by `Output` (`MeshDefaults`), and what is cached doesn't depend on them: extracting a material, or picking one for an output, finds the same mesh in the cache. A texture's entry is the decoded image (`textures/`). An .obj's (`obj/`) is its vertices, indices, sub-meshes, bounds and slots, and the materials of its `.mtl` as the files say them (`AppendMtl`), with the `.mtl` files as dependencies. The materials are built from those on every import, as they hold the ids of the textures they name, which the files the entry is made from don't have: the meta file of each texture is a dependency of the import but not of the entry (also one that isn't there, so adding the texture changes the material), and a texture's image changing imports nothing again. A model's (`gltf/`) is the geometry of every one of its meshes, in the order of the file, with the files its buffers are in as dependencies. Its scene and materials are built on every import, from what the file says, and the images it holds are the `textures/` entries of their bytes, decoded the same way. This is where what an import works out later goes too, like compressed textures.

### The asset manager's API

Each type has its own store, made as its `AssetTypeInfo` says the first time it is needed (`AssetManager::StoreOf<T>`, asserting that the type is registered). Where the type is known, ids carry it (`TypedAssetID<Texture>` is a `TextureID`), so a material's shader can't be given a texture, and ids of different types don't compare. One turns back into a plain `AssetID` by itself, and a plain one becomes a typed one by `TryAs<T>(id)` or `As<T>(id)`, which check its type (see Names under [Types](#types)). A reference that is missing keeps the type it was read as. The one place a type is erased is the store (`AssetStore`), which knows its `Type()` and whose `Find` gives a `ConstAnyPtr` (empty when there is none), `Patch` a `MutAnyPtr` for the call, `Insert` takes an `AnyValue` and refuses one of another type with an error, and `Erase` removes; code that knows the type makes the one checked cast to `TypedAssetStore<T>` and uses its `Get`, `Patch` and `Put`. The manager's `Find(AssetID)` is the same for an id whose type isn't known, and `Patch(AssetID, fn)` for a change to it. The import settings of a source are `FindSettings(id)` and `PatchSettings(id, fn)`.

- `Load<T>(path)` finds an asset by its path, with a warning if there is none or it is of another type, and loads it. `Load(id)` imports an asset that has no record and everything its fields refer to, recursively, and loading a loaded asset again loads what it gained since (the editor does after a change to the open scene). Loading a sub-asset imports its source. An asset that failed to import isn't tried again until a file of it changes. `Get(id)` gives a `const T&` and asserts that there is one, and `Find(id)` a `const T*` that is null for an invalid or removed id, one of another type and one that isn't loaded. It costs a hash lookup by id, so drawing can ask every frame, and never loads. The reference is valid until the assets change, so keep the id.
- **`Patch(id, fn)` is the one way to change an asset**, typed (`Patch(TypedAssetID<T>, fn(T&))`) or by `AssetID` (`fn(MutAnyPtr)`). It runs the callback on the stored asset and logs the change for the readers. It returns false, without running the callback, for an asset that is missing or can't be changed: `CanPatch(id)` is that one rule (a data asset of the project that is loaded, and not an engine asset, a sub-asset or an imported asset, which is made again from its source). Everything changes in memory only, and the file changes on `Save(id)`.
- **The manager doesn't know what is unsaved,** or who changes what: the editor's history does, for undo (see [Undo](#undo)). The editor changes assets through its `AssetEditor`, and its panels only get a `const AssetManager&`.
- **`PatchSettings(source, fn)` applies import settings**: it patches a copy of the settings, and if they changed it writes the `.meta`, imports the source again (keeping what it makes only if it was loaded) and logs the change. Nothing is unsaved by it, and settings that stay the same import nothing. `CanPatchSettings(id)` is its rule (a source of the project).
- **`Save(id)` writes the asset to its file**, refused for what isn't the project's own (`CanSave`). `Save(id, asset)` is for an asset whose live copy is somewhere else, which is what a scene is while it is open: it writes the given one to the file and only then stores it, so nothing changes if the write fails. Readers see the asset as changed, so other scenes' instances follow it.
- `FindSettings<I>(id)` are the settings an asset was imported with, which equal its `.meta` (the default for what it lacks), and null for a data asset. `SavedAsset<T>(id)` reads a data asset as it is stored. `Reimport(id)` imports it again from its file, which discards what was edited and not saved, and `Revert` is the same. `Create<T>(path, asset)` makes the file of a data asset, `CreateFile<T>(path, text)` a source file, and `CreateNew(type, path)` a new one of a type that says what one starts as (`CreatableTypes()` lists them). `WriteAsset` and `ParseAsset` are the text of a data asset without a file, for a recovery copy.
- `ForEachReference(value, visit)` calls visit with each asset a value refers to, as the fields of its type say, `LoadReferences(value)` loads what one refers to, and `Load(span<AssetID>)` loads each of the ids and what they refer to, with one visited set. `Scene::ForEachReference` is the same for what a live scene refers to, without copying it. The editor loads what an edit refers to with the edit, and what the open scene refers to again after undo and redo.
- `ReadChanges<T>()` gives an `AssetChangeReader<T>`, which follows the changes the type's store logged (an asset put, patched or erased) from where it was made: each `Take()` gives the ids that were added, changed (imported again, or edited) and removed since that reader's last, and a reader's first `Take()` gives every asset there is as added. Readers go at their own pace, the store keeps its log only until every reader has passed it and not at all while it has none, and the stores are never erased, so a reader outlives a type that is retired and revived. Each cache of `GpuAssets` holds one.
- `ReadImports<T>()` is the same kind of reader over the manager's own log of imports. It logs each import that succeeded, kept or not (Load, Reimport, `PatchSettings`, and a changed file: `ReimportChanged` finds it for a loaded asset, and `Refresh` for an imported source that isn't loaded), and each removal from the project. It is for what is made from what an asset imports as rather than from its loaded copy, as the thumbnails are. There is one log per type, which keeps an entry only while a reader hasn't passed it.
- `Refresh`, `Rename` and `Delete` change files. Refresh finds what is new, and what is back with its `.meta` after it went away, and removes what is gone. A source that is new or changed is imported for what it makes, as when the project opens, and what is new is loaded when it is used. A rename or a move also updates the references to the asset in the files that name its path. A file that another program changed at the same time is still read afterwards, as its change isn't taken for the manager's own.
- `SyncTypes()` takes in the types that were registered, retired or revived since it last did. `Load`, `Refresh`, `ReimportChanged` and `CreateNew` call it first, so a type registered later needs nothing else.
- There is no fold over the types in the code that draws or loads: untyped code asks the registry (`AssetTypes(Types())`) and the store of the type (`StoreFor(type)`).

Every file the manager writes (assets, new files, updated references and `.meta` files) goes through a temporary file next to it that is then renamed over it, so a write that fails halfway leaves the old file. A `.saving` file left by a crash isn't picked up as an asset. A file's id lives in the `.meta` written next to it, so those belong in version control. An id is a random 128-bit GUID (UUID version 4), written in its canonical text form. An engine resource has no `.meta`, so its id is the version 5 UUID of its path in a fixed namespace (`kAssetPathNamespace`), and so is the id of a missing reference written as only a path. A file moved along with its `.meta` keeps its id, also with another extension: if another importer reads it then, the asset it was is gone, and what the importer makes has the id.

A reference to an asset that isn't there, because its file is gone or was deleted, keeps its id and path: it is saved as it was, shows as missing in the Inspector, and works again once the file is back. A reference whose guid is unreadable or stale warns, and is repaired from its path when the file is imported. `AssetDatabase::Version()` changes when assets are added, removed or renamed, for whatever caches something worked out from what exists, like the Assets panel's tree.

### GpuAssets

`GpuAssets(AssetManager&, GpuResourceManager&)` maps the ids of shaders, textures, materials and meshes to their GPU copies, which it makes from what the manager imported, and the editor owns it beside the `SceneRenderer`, which asks it for what it draws. `Get(ShaderID)`, `Get(TextureID)`, `Get(MaterialID)` and `Get(MeshID)` only read, and give a fallback for what isn't there: an invalid handle for a shader or a texture (the backend's white one is used for a texture), the missing material for a material, and an empty `GpuMesh` for a mesh. `IsMissing(handle)` says whether a handle is that missing material, for code that has to tell. A kind is a GPU asset when `GpuAssets` has a `Get` for it, and nothing else says so.

It makes nothing itself. Each kind is a `GpuCache<GpuTraits<T>>` (`crimson/renderer/gpu_cache.hpp`, the traits in `crimson/assets/gpu/gpu_traits.hpp`), and what is the same for all of them is written once, in the cache:

- **The traits say how one kind is made.** `Key`, `Resource` and `Context` name what it is found by, what the GPU copy is and what making it needs. `Upload(context, key)` makes the copy (nothing if it can't, which the traits log), and `Destroy(gpu, resource)` frees it. Optional: `ChangeSource` (which keys were added, changed and removed, here an `AssetChangeReader<T>` of the manager: `ReadChanges`, or `ReadImports` for the thumbnails), `kOnRequest` (only make the keys that were asked for with `Request`, as the editor's thumbnails do), `Update` (bring the copy up to date in place, or say false for it to be made again), `Dependency` with `ForEachDependency` and `DependencyReplaced` (what the copy is made from besides its key, and how it follows a replacement), and `Dropped` (a key that is gone). A hook that is declared but doesn't have the signature the cache calls fails to compile, rather than being skipped.
- **`Sync` takes the changes and acts on them.** A key that changed is made again, or updated in place if the traits can, and the old copy waits in the cache's retired ones until `DestroyRetired`, so whatever was made from it can be updated first. A key that is gone has its copy retired. A key that didn't upload is tried again when it changes and when one of its dependencies is replaced. `Replaced()` says which keys were made, made again or retired, which is what the next cache is told.

`GpuAssets::Sync()` runs once a frame, before anything that uses the assets is recorded, and calls each cache's in the order the kinds are made from each other:

1. Shaders and textures are made again for what was added or changed.
2. Materials follow: one whose shader was replaced is made again (and one whose shader is gone has none, and draws as the missing one), one whose texture was replaced, removed or added is updated in place to point at the new one, or at the shader's default for the slot, and one that was only edited is updated in place with the same handle, by `UpdateMaterial`. What the GPU material was made from isn't kept: the asset is, and the last-applied values are what the asset says.
3. Meshes are uploaded.
4. What was retired is destroyed last, in the order materials, meshes, textures, shaders, so nothing refers to what is gone. The resource manager keeps each until the frames in flight are done with it.

An asset that doesn't upload is logged, and leaves its id without a GPU copy, so `Get` gives the fallback. A material whose shader isn't there, or doesn't compile, logs an error when it is tried, so deleting a shader that N materials use gives N errors, once each, and they are tried again when the shader is back. Destroying `GpuAssets` frees every copy, the materials before what they use. An edit never touches the GPU by itself: the panels edit while the UI is built, and the GPU's copy changes at the `Sync` after it, at the start of `ProjectSessionMode::Record`.

Importing an `.obj` makes a material for each material in its `.mtl` as a sub-asset of the mesh, with no file (see [Sub-assets and defaults](#sub-assets-and-defaults)). Assigning the mesh to a renderer fills its slots with them, and **Apply** under the mesh's Import Settings, or the **Reimport** item in the Assets panel, makes the ones the `.mtl` gained. Each is a material on `S_Lit`:

| `.mtl` | Material |
|:-------|:---------|
| `map_Kd` | `ColorMap` |
| `Kd` | `Color`, only without `map_Kd`, as exporters write a gray there that would darken the texture |
| `norm`, else `map_bump`, else `map_Disp` | `NormalMap`. Its texture needs sRGB turned off in its own Import Settings. |
| `Pr`, else `Ns` | `Roughness`, from `Ns` as `1 - sqrt(Ns / 1000)` |
| `Pm` | `Metallic` |
| `Ke`, `map_Ke` | `EmissiveColor`, `EmissiveMap` |
| `d` between 0 and 1 | transparent, with `d` as the alpha. A `d` of 0 is ignored, as exporters write it for opaque materials. |
| `map_d` | cutout, cut by the color texture's own alpha, as exporters give the mask separately even when the color texture has it |

Texture paths are relative to the `.mtl`, and one that isn't there is logged and left empty. What `S_Lit` has no slot for, such as `map_Ks`, is logged and left out. A value at the shader's default isn't written.

A `.mat` file is the material's fields. The values it sets are in two maps by the property's name: `"floats"` for those of one number and `"vectors"` for those of 2 to 4, always written as 4 numbers with the unused ones 0, as the shader says how many count. `"textures"` has its textures the same way. A matrix can't be set. A key it doesn't have is warned about when the file is read, as it is lost when it is saved. `.mat` files also set `"renderMode"` (`"opaque"`, `"transparent"` or `"cutout"`) and `"cull"` (`"back"`, `"front"` or `"none"`), which default to opaque and back. Transparent materials are alpha blended using the alpha the shader outputs, don't write depth, and draw after opaque ones in the order they were submitted. Cutout materials draw like opaque ones, but where the alpha is under the shader's `AlphaCutoff` there is nothing.

The shadow passes and the selection outline's mask only need depth, so they draw each mesh with its own material in `ShaderVariant::Depth`: its shader's `VSMain` and, if it declares one, its `PSDepth`, drawn as opaque. That is how a cutout's holes, or a shader that moves vertices, show up in its shadow. `shader_compiler::Compile` puts `PSDepth` in `ShaderBinary::PixelDepth`. Each backend makes a depth version of every shader from it: on Vulkan a pipeline with `GraphicsPipelineInfo::Variant`, and on OpenGL a second program, with only the vertex stage where there is no `PSDepth`. The outline mask is the outlined meshes' depth, which `S_Outline` reads as covered where it is under 1.

### glTF models

A `.gltf` or `.glb` is read by `GltfImporter` (cgltf, in `external/`), and its **main asset is a Scene**: the model's node tree, with an entity for each node. Its sub-assets are a Mesh for each glTF mesh, a Material for each glTF material and a Texture for each image the file holds that a material uses, so dropping the model into a scene makes an ordinary instance of it.

- **Root:** the scene's root is one the importer makes, without a name and at the origin, with the nodes under it, also when there is only one at the top. A node's transform, like an axis or scale conversion, stays on the node, as an instance's place is its own. Its id is `AssetID::FromName(source id, "root")`.
- **Nodes:** an entity for each node of the default scene (else the first, else every node that has no parent), in the order of the file, with the node's name, else its mesh's, else `Node`. Its transform is the node's local one, and shear, which the transform can't hold, is lost. A mirror stays a negative `Scale.x`. A node with a mesh gets a mesh renderer of the mesh's output, and one material for each of its slots. Cameras, lights, animation, skinning (a skinned mesh is imported in its bind pose, with a note in the log), morph targets, the scenes after the first, primitives that aren't triangles, UV sets other than the first, texture transforms and vertex colors are left out.
- **Entity ids:** an entity's id comes from the path of names that leads to it, `AssetID::FromName(source id, "node:" + path)`, with the names joined by `/`, and `\`, `/` and `[` escaped inside a name. The second sibling of a name has `[2]` after it, the third `[3]`, and so on in the order of the file. The ids are the same on every import, and when an exporter writes the nodes in another order, unless two siblings with the same name change places, so that what refers to an entity of an instance keeps finding it.
- **Meshes:** one for each glTF mesh, however many nodes use it, with its vertices in the mesh's own space, which is the node's, so the same mesh is the same asset wherever it is placed. Its material slots are the materials its primitives use, in the order they first do, and `default` for a primitive with none, which draws the default material. A TANGENT is used when the file has one, and the tangents of the UVs are worked out otherwise (MikkTSpace). A mesh with no triangles is left out, with a warning, and so are the renderers that would have used it. Positions aren't converted: glTF and the engine are both right-handed with +Y up, and the fronts of faces are counter-clockwise. The UVs aren't flipped either, as glTF's start at the top left, which is what an `.obj`'s are after its default flip.
- **Names:** every output of a model is made from a name, and there is one for meshes, materials and textures together, so they don't clash: a mesh or material takes the glTF name, else `mesh<N>` or `material<N>`, and a texture the image's name, else `image<N>`. A name that is taken, or is `default`, gets ` (2)`, ` (3)` and so on. They are worked out from the file alone, so that the ids they make are the same on every import.
- **Materials:** the shader comes from `extras.crimson`, which the Crimson exporter writes with the index of each texture (`base`, `mask`, `normal`, `emission` and `height`):

| Material has | Shader | Slots | Factors |
|:-------------|:-------|:------|:--------|
| `extras.crimson` with `height` | `S_LitMaskParallax` | `ColorMap` (base), `MaskMap`, `NormalMap`, `EmissiveMap`, `HeightMap` | `EmissiveColor` and `EmissiveStrength` only |
| `extras.crimson` without it | `S_LitMask` | the same without `HeightMap` | `EmissiveColor` and `EmissiveStrength` only |
| no `extras.crimson` | `S_Lit` | `ColorMap`, `NormalMap`, `MetallicRoughnessMap`, `OcclusionMap`, `EmissiveMap` | `Color`, `Metallic` and `Roughness` (glTF's 1 when the file says nothing), `EmissiveColor`, `EmissiveStrength`, `NormalStrength` and `OcclusionStrength` |

  The mask shaders scale their mask map by `Metallic`, `Roughness` and `Color`, which stay at 1, so glTF's factors for the standard slots aren't applied. The emissive factor is, as the shader's own `EmissiveColor` starts at black. A role whose index isn't a texture is warned about and left out, and `extras.crimson` that isn't an object is warned about and the material is made on `S_Lit`. In every shader `MASK` is a cutout with its `AlphaCutoff`, `BLEND` is transparent, and `doubleSided` has no culling. A material extension that isn't read (clearcoat, transmission and the like) is named once in the log.
- **Textures and sRGB:** an image in the file is a sub-asset made from its pixels, sRGB for the slots that hold colors (base color and emission) and linear for the others, so nothing has to be turned off by hand. An image used for both makes a second texture, `<name> (linear)`, from the same pixels, and one that nothing uses makes none. An image that is a file of the project (`.gltf` with its images beside it) isn't copied: the material uses the project's own texture, whose settings are its own, and one that holds data but is sRGB is warned about with its name and the slot, to be turned off in its Import Settings. A texture that can't be decoded is logged, and its slot is left empty.
- **Defaults of a model:** a row under Import Settings sets what a model hands out for a mesh, material or texture of it: its own, none, or an asset of the project. The scene and the materials of a glTF model use what the rows say, and an `.obj`'s materials are what `MeshDefaults` assigns. A row never changes a reference anywhere else. Materials can also be extracted. Meshes and textures can't, as they aren't saved as files of their own.
- **Cache and files:** the file's own buffers are read through `ImportSource`, so a change to a `.bin` imports the model again. Draco, meshopt and KTX2 are refused, as is any other extension a model requires that isn't read, with an error that names it, and so is a file that is cut short, isn't valid, or has accessors or indices that point outside their data.

### Sub-assets and defaults

An import makes one main asset and any number of **sub-assets**, named outputs of the types its importer declared. A mesh makes a material for each material of its `.mtl`, and a glTF model makes meshes, materials and textures besides its scene. A sub-asset is part of its import and nothing else: no file is made for it, and it can't be edited, renamed, deleted or reimported by itself.

- **Outputs:** the source's `.meta` lists every output its last import made, by name and type (`"outputs": [ { "name", "type" } ]`, `AssetInfo::Outputs`, written by `AssetDatabase::SetOutputs`), with no ids. Every source is imported when it is new or changed (see [Importing](#importing)), so its outputs, and the arrow of its tile, are known without loading it.
- **Ids:** an output's id is `AssetID::FromName(source id, name)`, so it is the same after every import, in every run and with no `.meta`. The database makes the records from the outputs whenever they change (`RebuildOutputs`): every output is a sub-asset, with the path `<source path>#<name>`, which a file can't have, and read-only (`CanPatch` is false). `AssetDatabase::Redirect` is only for engine assets that were renamed. The database lists the outputs (`OutputsOf`, `SubAssetsOf`, `List`), and `Output(source, name)` gives what the source hands out for one: the row's asset, none, or the sub-asset.
- **Rows:** what a model hands out for an output is an import setting, a map declared with `SubAssets<A>(key, &T::member)`, which the Inspector draws as a row for each output of that type. A row has three states in the `.meta`: a missing key is the sub-asset (shown as "<name> (imported)"), `null` is none, which means the same as a None slot of a mesh renderer, and a reference is that asset (`AssetDatabase::Replacement` reads them, without a load). The mesh importer's is its **Materials**, and a glTF model's are its **Meshes**, **Materials** and **Textures**. Extract is for the types that are saved whole, so for the materials only. The sub-asset itself is always there, listed, loaded and pickable, so a reference to it always means it.
- **Removed:** a name an import no longer makes is erased and becomes a missing reference, like a deleted file. Removing the source removes its sub-assets, and the files extracted from it stay. An import never changes another asset: a normal map is made linear in its own texture's Import Settings.
- **Extract:** `AssetManager::Extract(sub, path)` copies a sub-asset of a type that is saved whole to a file, and sets the source's row for it to the file. The sub-asset is untouched, and nothing that refers to it is rewritten. Removing the row, or resetting it, gives back exactly what was before. An unsaved edit of the settings keeps the row too. `Extract(span<SubAssetExtraction>)` does many at once, which is what **Extract All** uses: each source's settings are written and the source imported once however many of its sub-assets are in the call, and one that can't be extracted is logged and left out of the result, which has an empty id for it.
- **Defaults on assignment** are set by the `FieldAssigned` of the component's plugin (see [Panels and menus](#panels-and-menus)). `FinishAssign` calls it once the editor gave a field a value, for the Inspector and for `AssignAsset` (an asset dropped on an entity, or one it spawns from). Reading a scene and undo don't, so the defaults are set once, when the user chooses, in the same edit as the field.
- The mesh renderer's plugin (`MeshDefaults`) sizes `MaterialAssets` to the mesh's slots and sets each to what the model hands out for the output of that name (`Output`): the sub-asset, or the asset its row names. A row that is none leaves its slot empty. The outputs are the mesh's own, or its source's when the mesh is a sub-asset, as a glTF mesh's slots are named after materials that come from the same import. One that was deleted, or isn't a material, leaves its slot empty. A renderer that already has its slots keeps them when a row changes, which is for the scenes that use the model to carry, as an edit of a scene reaches every instance. With no mesh, or one that fails to load, it leaves the list as it is, so clearing the field by mistake loses nothing.
- The presets set the mesh directly and don't run it, which is fine as the engine's meshes make no sub-assets.
- A model's images are sub-assets with no file, so the Assets panel and the Inspector preview them from what was imported, once they are loaded (`AssetThumbnails` previews the loaded `Texture`), and show their size from it, with no **File** row. Only an asset that is its own file (`CanSave`: not an engine asset, a sub-asset or an imported one) is opened, edited and saved whole, so the scene of a model never opens, and its instance in another scene has no **Open Source**.
- Existing scenes with empty slots are not filled when they are read. That would be the old fallback under another name, and reading would depend on the import. Such a slot draws the default material until the mesh is assigned again.

### Engine assets

The engine's own shaders, materials, meshes and scenes live in the `resources/` folders of the libraries that read them: the shaders in `engine/renderer/resources/`, the materials and meshes in `engine/assets/resources/`, and the scenes in `engine/scene/resources/`. Their paths below `engine/` in the asset database are the same as ever. `crimson::engine_resources` embeds them into one table (`crimson_embed_resources`, in `cmake/`), and the editor and the test programs pass it to `AssetManager`, `ProjectRuntime`, the shader compiler and `ExportShaderIncludes`. They are always available under `engine/`, read-only and with the same ids in every project, so a project's material can use `"shader": "engine/shaders/S_Lit.hlsl"`. They are named with a prefix for their kind (`S_` shaders, `M_` materials, `SM_` meshes, `T_` textures, `SC_` scenes). Whatever is under an `internal/` folder, of any kind, is left out of the asset picker and the Assets panel: the shaders and materials only the renderer uses, for tone mapping, shadows and the selection outline, and the scene a new one is copied from. The picker lists the rest, marked as the engine's, and the Assets panel shows it only with **Show Engine Content**, under an Engine root apart from the project's folders, and a project can't have a folder of its own named `engine`. A renamed engine asset can get a line in `kRenamedEngineAssets` (`engine_renames.hpp`): what was saved with its old path or id still finds it, through any later renames too, and opening a project writes the new path into its `.mat` and `.scene` files.

The built-in meshes are sized like Unity's: `engine/meshes/SM_Cube.obj` (1 m), `SM_Sphere.obj` (1 m across), `SM_Cylinder.obj` and `SM_Capsule.obj` (2 m tall, 1 m across), `SM_Plane.obj` (10 m, facing up) and `SM_Quad.obj` (1 m, facing +Z). `tools/generate_primitives.ps1` makes them, so a change goes there and the script is run again.

The embedded files are kept in Git LFS, like the editor's, and CI pulls `engine/*/resources/`, `editor/core/resources/` and `editor/ui/resources/` from LFS before building.

## Editor

`EditorApplication` owns what lives for the whole run (the UI, input, the recent projects and the user's settings) and shows one `AppMode` at a time. It draws to a window and graphics backend that `main` opens and keeps alive longer than it, and it takes the window's events while it lives (`Window::SetEventCallback`). Modes are only swapped between frames, so a mode can free its GPU resources when it is destroyed.

- `ProjectManagerMode` - shown on start. Lists the recent projects, and creates, imports or opens one. `--project <folder>` skips it.
- `ProjectSessionMode` - the editor with one project open. Its `ProjectSession`, scene renderer and panels all live and die with it, and **File > Close Project** goes back to the project manager. The session holds the project's document without a window or a GPU: the asset manager, the scene and its settings, the editors that change them, undo, what is selected, saving, closing and the recovery copies. The mode draws it, and the dialogs ask it what to do.

A project is a folder with a `project.crimson` file and an `assets/` folder. It opens on the scene that was last open, or on its first one, and one with no scenes gets a new `scenes/main.scene`. `project.crimson` holds the project's name and version, which opening it reads with no assets, and a `settings` section that `project_settings::Read` reads once the assets are there. Its references are read and written like those in asset files, so they follow a moved asset and are kept as missing when their asset is gone. The settings are the main scene, the one a built game starts with, the [input actions](#input-actions), and gravity and the collision layers ([Physics](#physics)), all set in **Edit > Project Settings**. The main scene is separate from the scene the editor opens, which stays per user. Each is read on its own. Input actions or physics settings that can't be read, after a typo in a file that was edited by hand, are an error in `ProjectSettings` (`UnreadableSection`), which keeps their section to write it back as it was. Their page then says what is wrong, and a game runs without actions, or with normal gravity and without collision layers, until the file is corrected and the project opened again. A project where they are still the starter's has none in its file, so that opening it doesn't change it. Opening a project also copies the engine's shader headers into its data folder and lists them in `shadertoolsconfig.json`, so code editors with HLSL Tools find them. The data folder also holds `cache/`, what importing the project's files made, and `recovery/`, copies of unsaved scenes.

### How the UI is drawn and fed

**The engine doesn't link ImGui and has no UI concepts.** The editor's UI layer (below) owns the ImGui context, and `EditorApplication` holds it as one `ui::Host`, made from the window and the backend it is given. It is destroyed before them, with the context last. Inside the layer there are two classes of glue, which nothing outside it can see:

- **`ImGuiPlatform`** turns the window's events into ImGui's input events, and keeps the display's size, the time of the frame and the mouse cursor ImGui wants up to date before each `ImGui::NewFrame()`. ImGui's clipboard is the window's. While a text field is typed in, the window is asked for text at its cursor (`Window::SetTextInput`). A key without a `Key` never reaches ImGui, though what it types does. Nothing in the editor reaches into SDL.
- **`ImGuiRenderer`** records ImGui's draw data as an `Overlay` pass, through `GpuResourceManager` and `FrameRecorder` like any other code. It has one material, made from `editor/ui/resources/shaders/S_ImGui.hlsl`, for all of the UI, and each draw sets its texture with `MaterialProperties`, so there is no material for each texture. Its vertices and indices go into Stream buffers updated every frame, and each ImGui clip rect is the draw's `Scissor`. ImGui's own textures, the fonts, are kept as engine textures (`ImGuiBackendFlags_RendererHasTextures`) in a `GpuCache` keyed by ImGui's `ImTextureData`: the cache's change source reads the status ImGui gives each texture (create, update, destroy), and its traits make the texture, copy the rects that changed and destroy it, and set the texture's id and status for ImGui. A destroy isn't waited out, as the resource manager keeps a destroyed texture until the frames in flight are done with it.
- **What the editor uploads goes through a `GpuCache` too** (see [GpuAssets](#gpuassets)). `AssetThumbnails` (a texture asset's preview, shown as stored: not sRGB-decoded, with mips) and `EditorIcons` (the UI's own images, decoded from the executable) are caches that make only what is asked for: `Get` gives what there is and asks for the rest, and the `Sync` between frames (`ProjectSessionMode::Update`, `EditorApplication::RunFrame`) makes it, so an image shows from the frame after it was first drawn. A thumbnail follows its texture's imports (`ReadImports`), loaded or not, so its file changing on disk (found by `Refresh` when it isn't loaded), applying its import settings and undoing that all make it again, a file that no longer imports leaves the last preview, and deleting the texture, or `Refresh` finding it gone, retires it.
- **An `ImTextureID` is a `TextureHandle`.** The layer converts between them (`imgui_convert.hpp`), so showing a render target or a texture asset needs no registering, and a texture can be destroyed without telling ImGui first.

A frame is `Host::Build`, which starts the UI frame, calls the mode's `DrawUI` and renders it to draw data, then the mode's `Record`, and then `Host::RecordPass`, which records that draw data as the UI pass. The UI goes first as it decides what is seen, so a panel that comes to the front, and what a panel changed, is drawn in the same frame. The gizmo's drag is the exception: its edit waits until after the frame, as the handles were drawn where the entity was, and it has to be drawn there too. What the UI shows must not be destroyed until the frame is submitted, so what would do that waits for the mode's `Update` after it (`EditorContext::Deferred`, `ViewTarget::FitTo`).

### The UI layer

`crimson_editor_ui` (`editor/ui/`, headers under `crimson/editor/ui/`) is a static library, and the only code in the editor that knows ImGui and ImGuizmo. They are `PRIVATE` to it, so a panel or a mode that includes `<imgui.h>` doesn't compile, and neither precompiles it. Tests may link ImGui, as they test the layer and its glue. This is how Unreal keeps Slate in modules of their own, and Godot's `editor/` is apart from `scene/gui`. Its parts:

- **Panel framework:** `Panel`, `PanelInfo`, `Workspace` and `Command`, below.
- **Vocabulary:** what panels and modes draw with, in the layer's own types (`ui::Color`, `ui::Rect`, `glm` vectors) and none of ImGui's. `widgets.hpp` (text, buttons, fields, a search box, combos, selectables, tree rows, tiles), `layout.hpp` (`Row`, `TileGrid`, `Region`, `Table`, ids, disabling, fonts, sections, metrics), `menus.hpp` (menus, context menus, popups, modals), `painter.hpp` (shapes, text, icons and images by hand), `drag_drop.hpp`, `gizmo.hpp` (ImGuizmo as one call), `input.hpp` (keys, the mouse and the last item), `window.hpp` and the Inspector's rows in `property_fields.hpp`.
- **Theme, fonts and icons:** the tokens in `editor_theme.hpp`, the fonts and shader in `editor/ui/resources/`, and `icons.hpp`.
- **Host:** `ui::Host` owns the context, the platform glue and the renderer, and applies the theme.

Items drawn in a `Row` share a line. A row only places the items of the window it was started in, so a tooltip or a popup drawn in the middle of it isn't pulled onto its line.

The panels are in the editor, not in the layer, and only use it.

### Panels and menus

Panels derive from `ui::Panel` and are owned by a `ui::Workspace`, which draws the main menu, the dockspace and every open panel into the one frame ImGui builds, which the UI pass records (see above). They share an `EditorContext`, and reach the scene, the assets, undo and the selection only through its `Session`. That gives them a `const Scene&` and a `const AssetManager&` to read, and a `SceneEditor` and an `AssetEditor` to change them, so a change that undo doesn't know of doesn't compile. A first start builds a default layout, later starts use the one saved in `imgui.ini`, and **View > Reset Layout** restores the default.

- **The descriptor:** a panel passes a `ui::PanelInfo` to `Panel`: its title, an icon, a dock slot, a tab order within the slot, whether it can be closed and whether it is open at the start. The title is the window's key in `imgui.ini`, so it never changes. The slots (`Left`, `Center`, `Bottom`, `Right`, `RightBottom` and `Floating`) are the areas of the default layout, and a panel is docked into its slot's area. The panels are drawn, and so tabbed, by slot and then tab order, never by the order they were added in. A panel a saved layout doesn't know yet docks next to one of its slot. The workspace opens the window and calls the panel's `Draw()` inside it.
- **View:** a toggle with the icon for each panel that can be closed, and **Reset Layout**. Every panel but Scene can be closed. Which panels are closed isn't saved, as ImGui doesn't save it, so they open again on the next start.
- **Commands:** a `ui::Command` has a menu path (`"Edit/Rename"`), a priority, shortcuts, an enabled check and an action. The workspace builds the main menu from them, shows the first shortcut of each, and runs them when their keys are pressed. One given to the workspace is global. One a panel adds with `AddCommand` is scoped: it is in the menu while the panel is open, and its shortcut fires only while the panel has focus. Menus come in the order of their lowest priority and items in the order of theirs, with a separator after a gap of more than 10, as in Unity's `MenuItem`. File starts at 0, Edit at 100 and Create at 200, and View is built by the workspace, last. Context menus stay with their panel, as they depend on what was clicked.
- **Shortcut dispatch:** a chord with Ctrl goes through ImGui's `Shortcut` routing, so a text field that is active keeps the ones it uses (`Ctrl+Z`, `Y`, `A`, `C`, `V` and `X`), while `Ctrl+S` still saves while typing. A chord without Ctrl or Alt, such as `F` or `Delete`, never fires while text is typed. Undo and redo wait until after the frame, like their menu items, as undoing can create entities.
- **Notifications:** `Notifications` shows errors, from anywhere in the engine, and finished saves in the bottom right corner, so they are seen with the Console closed. It reads the same `Logger` the Console does. `ProjectSessionMode` owns it and draws it after the workspace, and clicking a message about a problem shows the Console.

| Panel | What it does |
|:------|:-------------|
| **Scene** | the scene's render target, with an [ImGuizmo](https://github.com/CedricGuillemet/ImGuizmo) gizmo on the selection and a toolbar for its tool and axes. Picking raycasts the meshes' bounds. The toolbar's camera button looks through the selected camera, which stays the one looked through when the selection changes, and pauses the editor camera without moving it. It turns off when that camera is destroyed or loses its component. |
| **Game** | the scene's main camera (`GamePanel`), in a tab next to Scene, also without Play, without outline or gizmo. It is as free in shape as its space, or has a fixed ratio, and says when no camera is active. Its picture and the Scene's are a `ViewTarget` each, and only a visible panel is drawn (`Panel::IsVisible`). The Game's target follows the size of the picture once that stayed the same for a moment, as each size costs new pipelines, and is drawn scaled until then. |
| **Hierarchy** | the entity tree, with search, rename in place and the create menu, which has a submenu for each menu name the components' presets use. Dragging onto the middle of an entity reparents, between two entities (the top and bottom quarter of a row, `drag_drop::AcceptRow`) puts it there, which is saved, and onto the root or the empty area puts it last under the root, where one that is there already keeps its place. The root is the row at the top. It is called what the scene's file is until it is given another name (`EntityName`), which every place that shows an entity goes by, and typing the file's name makes it follow the file again. It can be renamed, copied and dragged into a field, but not moved, duplicated or deleted. Duplicate, Copy, Paste and Paste as Child are in the Edit menu and the context menu (`entity_commands.hpp`), and what is inside an instance can't be reordered, pasted onto or duplicated. An instance's context menu also has **Unpack**, greyed out while its scene can't be used. Any row can be dragged into a field that names an entity, also one inside an instance. A row is selected when the mouse is let go on it, so dragging one leaves the Inspector on what was selected. Clicking an entity field shows its entity here (`EditorContext::ShowEntity`): what it is under opens, and it is marked for a moment without being selected. |
| **Inspector** | the selected entity or asset, each drawn by one `InspectorView` (`inspector/inspector_view.hpp`) from what its type registered: a section of its fields (a component's with its icon, and **Remove Component** when it can be added), then the sections its `TypePlugin` adds, and for an imported asset **Import Settings**. Components and assets look the same: the same sections, field widgets and rows. A view is bound to one object, can be drawn anywhere (a material's on its own, say), and is made again when another is selected, which tells the old one it is left. A component's context menu also has **Copy Values** and **Paste Values** (only onto the same type), and **Paste as New Component** for an entity that doesn't have it. **Add Component** lists what is registered. Rows are drawn by the kind of the value (`DrawValue`), so a component of your own gets the same ones: a struct folds and has a row for each of its fields, and a list or a map a row for each entry. Custom code is a `TypePlugin` (`inspector/type_plugin.hpp`): `Handles(type)` says which types it is for, by comparing `&type` with a `TypeOf<T>()`, and it can add sections and react to a field that changed (`InspectorAddon`), draw a field in one of them instead of in a row (`DrawsField`, as the mesh renderer's materials are one per slot of its mesh), set what follows from a field that was given a value (`FieldAssigned`), open the asset (`HasOpen`, `CanOpen`, `Open`), give a thumbnail, and say what dropping it in the Scene view does. `MakeTypePlugins()` (`type_plugins.cpp`) is the one place that lists them, and a type with none is drawn from its registration alone. Materials take what their shader doesn't have away once the shader's picker is closed, and show its properties and textures; textures show a preview that fits the width, and details; meshes show their details, and under Import Settings a **Materials** list with a row for each material of the model, which shows "<name> (imported)" for the one the import makes, None, or the asset picked, with Reset going back to the imported one. Components and assets are drawn on a copy, and written back only if it is different afterwards, so a frame that changes nothing is no edit. Data assets (materials) have no buttons of their own: they are saved with **Save All** or `Ctrl+S`, and undone with `Ctrl+Z`, and an unsaved one is marked with `*`. Imported assets (textures, meshes, shaders) show their settings under **Import Settings** as a draft: nothing changes until **Apply**, which is `EditSettings` (it writes the `.meta` and imports the asset again) and one undo step named "Apply Import Settings", and **Revert** drops the draft. Both are enabled while the draft differs from what is applied, and the draft is dropped when the applied settings change underneath it, as undoing an Apply does. What can't be changed, an engine asset, a sub-asset (whose header says its name, and "made by" its source's file) or a component that an instance has from its scene, is drawn greyed. A sub-asset is called by its own name everywhere, and a picker or field adds its source's file name in muted text, as the same name is in several models (`AssetSourceName`). Hovering an asset shows the same text in the field, the picker and the Assets panel (`AssetTooltip`): a file's path, or a sub-asset's name with its source's path after it. Asset fields are object fields with a picker button: the asset's icon or thumbnail and its name, and a window with a search box, a list or grid view, **None** and the current asset highlighted. Entity fields (`EntityField`) work the same way: the entity's icon and name with where it is ("in Player 1 / Head"), and the same window with a list in the order of the Hierarchy. That window is one `PickerWindow`, which knows nothing of assets or entities: a field opens it with a `PickerContent`, which `asset_picker::Content` and `entity_picker::Content` make. A choice applies at once, Enter or a double-click closes it, and Escape puts back what the field had. The picker closes once the field that opened it isn't drawn any more, and each selection's fields have ids of their own, so a choice never reaches another selection's field. Clicking the name shows the asset in the Assets panel, also for a field that can't be changed. The Assets panel's **Reimport** item is for imported project assets and is greyed out for the others. |
| **Assets** | the project's files and the engine's, with a folder tree, a grid, search, and dragging into the Inspector or the Scene view. A source whose import made anything besides its asset has an arrow on its tile, and unfolded its main asset and then its sub-assets follow it as smaller tiles on a tint, which are dragged, selected and shown like any asset (search finds them by name, with their source). What the grid shows is worked out apart from drawing it (`asset_tiles`). **Extract** in a sub-asset's menu copies it to a file next to its source, which the model hands out from then on, and the sub-asset stays in the fold-out. **Extract All** in its source's menu does it for every sub-asset that can be and has no row set, in one call, naming each after its material and numbering a name that is taken by a file or by another of them (`asset_tiles::ExtractPaths`). **New** lists the types that can be made (`CreatableTypes`), and **Open** is what the type's plugin has, so scenes have it too, except the scene of a model. In the Scene view, what a component registered as `SpawnsFrom` (a mesh) makes a new entity, what one registered as `DropTarget` (a material) goes on the entity under the mouse, and a scene becomes an instance, a model's too. An entity dropped from the Hierarchy on a folder, in the tree or the grid, or anywhere else in the grid for the folder shown, becomes a scene there (see [Scene files](#scene-files)), and the new file flashes. Shaders open in the External Script Editor, other files in the system's program (`system_shell.hpp`). Files changed outside the editor appear when it regains focus. |
| **Console** | the log, grouped and filtered by level. It can be logged to from any thread: entries wait in a queue until the panel is drawn. |
| **Scene Settings** | what is saved with the scene apart from its entities: ambient light, the main camera (an entity field that takes only cameras, or Automatic, the first active one), and post-processing (exposure and tone mapper) for now |
| **Project Settings** | what is saved in `project.crimson` and shared by everyone on the project, with a page for the main scene and one for the input actions (`InputPage`). A change goes to the session, which writes the file. The input actions are edited in a copy, which goes there once nothing is being edited and no name has a problem. It isn't undone with `Ctrl+Z`, like Preferences. Opened from **Edit > Project Settings** or **View**. |
| **Stats** | FPS, frame, CPU and wait times, draw calls, triangles, passes and bind counts |
| **Shadow Map** | the shadow atlas |

The Scene view is seen from the editor's own camera (`PerspectiveCamera`, moved by `SceneCameraController`), which isn't part of the scene and is never saved. `SceneView` picks what the view is seen from, rendering, picking, drops and the gizmo all read: that camera, or a scene camera while one is looked through. Looking through only pauses the editor camera, so turning it off puts the view back where it was.

### Rotations in the Inspector

A rotation is shown and typed as angles in degrees, turning around X first, then Y, then Z (`rotation_angles.hpp`). Only the editor has angles, and what is stored is never rounded for them.

- **Round angles are shown round.** A quaternion of floats doesn't give back exactly 90, and near 90 degrees around Y, X and Z can come out half a degree off. So of the angles that give the same rotation, but for the rounding of floats, `ToDegrees` gives the roundest, and the small ones: 120 around Y is (0, 120, 0) and not (180, 60, 180). At 90 degrees around Y, where X and Z turn around the same axis, all of it is in X. Near that, X and Z can come back rounder once the typed ones are gone, as both turn by almost the same. A third decimal can be lost from about 75 degrees around Y on, and a second from about 88.5, such as (12.31, 89, 56.71) as (12.3, 89, 56.7).
- **Typed angles stay as they were typed,** like 270 or 400, while they give exactly the rotation that the value has. The field keeps them in the UI's storage until the editor closes, and no file or component has them. They also keep a drag going: past some angle the small ones are others, whose Y turns the other way. Another rotation, from undo or the gizmo, shows its own.
- **The gizmo keeps the rotation it doesn't change.** It takes a matrix apart on every frame of a drag, and that rounding would add up.

### Undo

**The editor changes things through two classes, which make the change and record it.** `SceneEditor` is for the open scene and `AssetEditor` for the project's assets. Panels have nothing else to change either with, and the engine knows nothing of undo. In both, `Edit` runs its callback on a copy and writes that back only if it is different:

```cpp
editor.Edit<TransformComponent>(entity, [&](TransformComponent& transform) { transform.Position = position; }, "Move");
```

- **`Patch` changes something, and `Edit` is a `Patch` with undo.** Engine and game code patches, and the editor edits.
- **Scene:** `SceneEditor` also has `Put` (add or replace a component), `Remove`, `Create`, `CreateInstance`, `Duplicate`, `Paste`, `Destroy`, `Place` (another parent, or place among the siblings), `MakeInstance`, `Unpack` and `SetSettings`. It takes a `ConstEntity` only to say which entity is meant, and one that is gone makes a call do nothing. What an edit refers to is loaded with it.
- **Assets:** `AssetEditor` has `Edit` for a data asset and `EditSettings` for the import settings of a source. A step holds the asset itself or the settings and not what is imported from them, so a texture's settings don't copy its pixels. It also has the file operations that panels use (`CreateNew`, `Create`, `Extract`, `Rename`, `Delete`, `Refresh`, `Reimport`), which can't be undone.
- **Project settings:** `ProjectSession::SetProjectSettings` saves them at once and records the change, so they are never unsaved, and undo and redo write the project file again.

**`EditHistory` keeps the steps,** and knows nothing of what is edited. A change is an `EditChange`, given to `Record` right after it was made. What is recorded until `Commit` is one step, and undo goes through its changes in reverse, so edits of the scene and of assets are undone in the order they were made.

- **A long drag is one change:** a change merges into an earlier one of the same thing (`Merge`), as long as only values were set in between. One that ends where it started is dropped, and a step with none left isn't kept.
- **A step is called** what its first remaining change is, which is the text of the Undo and Redo menu items ("Undo Move"). An edit says it, or it is made from what was edited ("Edit Light").
- **When a step ends:** on every update of the session where nothing is held, which is a field, the gizmo or the picker (`ProjectSessionMode::IsEditing`). So a whole drag, typing a name or a visit to the picker is one step. Undo and redo do nothing while something is held. Saving and closing always end the step.
- **What undo puts back** is only what changed, so the rest of the scene, its entity handles and the Hierarchy's open nodes stay as they are. A deleted entity comes back with what was under it, its ids and its place among its siblings. It is a new entity, so changes refer to entities by their ids. What was selected when it went is selected again, if nothing else is. Undoing and redoing making a scene or unpacking puts what the entity had before or after back into the same entity, from a snapshot, so references from outside come back too. An instance it puts back has its scene as the file is then, and if that file is gone or would make the open scene contain itself, the step is refused with an error: nothing changes, and it stays to be tried again. A change of what is gone, such as a deleted asset, is stepped past instead. Undoing the making of a scene never deletes the file.
- **A change of something that is gone**, like an asset that was deleted, does nothing. So does one of import settings whose source another importer reads now.

**What is unsaved, only the history knows.** Each content a document (the open scene or a data asset) has had is a state with an id, and the history keeps which one it is in and which one its file says. It is unsaved when the two differ, or when an edit of it is still being recorded.

| What happens | The states |
|:-------------|:-----------|
| a step | leads from one state to a new one. Undo leads back and redo forward, so undoing to what was saved is saved again. |
| the document is saved (`MarkSaved`) | the file says the state it is in |
| its file is read again (`MarkRead`) | a new state, which the file says. No older step leads to it, so undoing one makes the document unsaved. |
| its file changed, and that is ignored to keep an edit (`MarkUnsaved`) | the file says none of them, so it is unsaved until it is saved or read, whatever is undone |
| its file is gone (`Forget`) | nothing of it is unsaved. If it comes back, it is as its file says then. |

A changed file that doesn't import changes nothing: the asset stays the last version that did, and isn't marked, as saving it would write over what somebody may still be editing. Applying import settings leaves nothing unsaved, as the `.meta` is written.

- **What resets it:** opening another scene, which clears the whole history. A scene that changed on disk and is reloaded does too. What was unsaved stays so, but for the scene.
- **While playing,** the steps from before Play are set aside (`BeginBranch`), so they can't be undone or redone, and `EndBranch` at Stop puts what was recorded meanwhile after them. That is only edits of assets and project settings: the running scene's `SceneEditor` has no history. Without any, undo and redo are as they were before Play. With some, what could be redone before Play goes, as after any edit. If play alone made more than 100 steps, the older ones go as well, however many were undone again, as they no longer lead up to what is left. A mark where undo stops wouldn't do, as redo would reach steps from before Play, and 100 edits would push out all of them.
- **The shortcuts:** `Ctrl+Z`, and `Ctrl+Y` or `Ctrl+Shift+Z`, except in a text field, which has its own undo. The 100 latest steps are kept.

### Recovering unsaved scenes

A copy of the open scene's unsaved changes is kept, to offer back after the editor didn't close normally. `RecoveryFiles` keeps named copies in `.crimson/recovery/`, knowing only names and bytes. It writes them on one background thread through `WriteFileSafely` (a temp file, then a rename), and from the main thread everything behaves as if the writes were synchronous: asking about a file waits for its write.

- **Writing:** every 30 seconds, and when Play starts, as code of the game can take the editor with it, `ProjectSession` writes the open scene on the main thread, as that reads the live scene (`Scene::WriteTo`) and the asset manager, if it is unsaved and the history has moved since the last copy, so only the disk write is on the other thread. A copy is named `<scene id>.scene`.
- **Offering:** every scene load checks for a copy. One that isn't newer than the scene's file is deleted without asking. A newer one opens a **Recover Scene** dialog with when it was written. **Restore** opens it as unsaved changes, which stay unsaved whatever undo goes back to: the file is untouched until the scene is saved. **Discard** deletes the copy. One that can't be read, such as one of a newer version, is renamed to `<scene id>.scene.1` (or the next free number), which the log says, and nothing removes it. No copy is written while one is offered, so work that wasn't saved is never written over.
- **Removing:** on a successful save, on a normal close of the project, quitting or switching scenes (including **Discard** in the unsaved changes dialog), when the scene's changes are undone back to its file, and when the scene's file is deleted. Only a copy this session wrote or restored is removed, so one that was offered and not answered stays for next time.
- **A scene file that changes on disk** while the open scene has unsaved edits asks whether to reload it (losing the edits) or keep them (the next save writes over the file). Without unsaved edits it reloads, and is as its file says.
- **Not covered:** unsaved asset edits (#146).

### Play mode

Play copies the open scene into a second one and runs a `Game` on the copy (`PlayMode`). The session shows either the open scene or the running one, each an `EditorScene`: a scene with its `SceneEditor`, so panels ask the session for the scene and its editor as always and don't ask whether the game plays. The running scene is thrown away at Stop. Everything else is real and works as always.

| What | While playing |
|:-----|:--------------|
| Hierarchy, Inspector, Scene Settings, Scene view, entity picker | the running scene, editable, without undo. The engine's entity at its top isn't shown (`ProjectSession::GetListed`), and new entities go under the open scene's top (`GetTop`) |
| Materials, import settings, project settings and file operations | as always, and they stay. The edits of assets and project settings can be undone back to Play, and after Stop as well |
| Saving | writes the assets and the edited scene, never the running one |
| Recovery | the edited scene's copy, which edits of the running one don't write again |
| Opening another scene, or the open one's file is deleted | play stops first. Unsaved changes are asked about before, and Cancel goes on playing |
| The scene's file changed on disk | the edited scene is read again or the question comes, as when editing, and the game goes on with its copy |

The selection goes to the same entity of the other scene at Play and at Stop, by its id, and is cleared for one that only the game had. Play and Stop wait until nothing is being edited. Play, Pause, Step and Stop are in the middle of the menu bar (`Workspace::SetToolbar`), and a colored frame around the window shows that the game runs. The running game gets the `AssetManager`, an `Input`, which is a copy of the state each frame, an `InputService` and `Physics` as services of its engine scope. The last two have the project's settings as they were at Play. A body whose transform is edited is teleported there (`SceneEditor::SetAfterWrite`), as physics would put it back. Paused, it runs one fixed step when asked. Play brings the Game panel to the front.

The game has the input after a click into the Game panel, from when the button is let go, until Shift+Esc, another panel is focused or the game stops. Then the `Input` it gets is the window's, with the mouse measured from the picture (`Input::SeenFrom`), and otherwise empty, so no key stays pressed. Meanwhile key presses and typed text don't reach the UI (`AppMode::TakeEvent`), so that Ctrl+Z in the game never undoes in the editor, while releases do, for a key that went down before to come up there. What a system changes in an asset changes the real one, as assets are shared.

### Look and layout

- **Theme:** the editor's colors and sizes are named once in `crimson/editor/ui/editor_theme.hpp` as design tokens (surfaces, one accent, status colors, a spacing scale, one radius, a type scale and a muted color for each kind of asset), and panels use those names rather than writing values out. The size follows the monitor's scaling when the editor starts. [ui.md](ui.md) has the tokens and the rules for them.
- **Fonts and icons:** Inter Regular and Bold are used for text, at 14 px, with the [Lucide](https://lucide.dev) icon font merged into both, so a label can hold an icon from `crimson/editor/ui/icons.hpp`. Inter is loaded without its private use area, which is where Lucide's icons are. The fonts live in `editor/ui/resources/` and are bundled like the engine's resources, but never go through the asset manager. Their licenses are in [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md).
- **Inspector rows:** they come from `crimson/editor/ui/property_fields.hpp`.
  - The label sits in a column on the left.
  - Vector fields have a stripe for each axis.
  - Right-clicking a field or its label offers **Reset to default**: a component's own default, a material property's `@default` from its shader, or no texture.

### Per-user files

Kept in `%APPDATA%/Crimson` on Windows, and `~/.config/crimson` elsewhere:

- `imgui.ini`: the layout
- `recent_projects.json`: the projects the project manager lists, and the scene each was last on
- `settings.json`: the preferences, such as the External Script Editor

What can be made again is kept in the cache folder instead, which holds nothing else: `%LOCALAPPDATA%/Crimson/Cache` on Windows, and `~/.cache/crimson` elsewhere (`$XDG_CACHE_HOME/crimson` if it is set). What importing the engine's own assets makes goes in it, with a folder per kind of import, and the stamps of those assets in `imports/`. What nothing has used for 30 days is removed when the editor starts:

- `shaders/`: the compiled built-in shaders. `CRIMSON_CACHE` names another folder to use instead, as the GPU tests and CI do to share one.
