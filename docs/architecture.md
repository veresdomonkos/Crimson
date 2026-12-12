# Architecture

How Crimson is put together, for working on the engine and the editor. Writing shaders has its own page, [shaders.md](shaders.md), and building, testing and releasing are in [development.md](development.md).

```mermaid
flowchart TD
    App[EditorApplication] --> GB[GraphicsBackend]
    GB --> Dev[GraphicsDevice]
    GB --> Res[GpuResourceManager]
    GB --> Ren[Renderer]
    App --> Win[Window]
    Win --> GB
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
  engine/            core, renderer, backends (vulkan/, opengl/), asset manager, scene, resources/
  editor/            Crimson Editor: the application, its modes, the panels, resources/
  tests/             engine/ and editor/ (no GPU), gpu/ (the real backends), support/ (fakes and helpers)
  samples/Demo/      a project with test meshes and materials
  tools/             scripts that make the built-in meshes and the screenshots
  cmake/             embedding files into the executable, linking statically
  docs/              these pages, and the screenshots
  external/          glfw, glad, glm, fmt, imgui, entt, glslang, ImGuizmo, json, nativefiledialog-extended, spirv-cross, SPIRV-Headers, SPIRV-Tools, spirv-reflect, stb_image, tinyobjloader, tracy, VulkanMemoryAllocator
```

Each of `engine/` and `editor/` keeps its headers in `include/` (`crimson/...` and `crimson_editor/...`) and its sources in `src/`.

## Two backends, one API

Vulkan 1.3 (dynamic rendering, synchronization2) and OpenGL 4.5 implement the same `GpuResourceManager` and `Renderer` interfaces, so code above them never touches a native API type. The backend is picked when the `EditorApplication` is created, from `--vulkan` or `--opengl` (see `editor/src/main.cpp`).

### GraphicsBackend

The window makes the graphics backend for its own API, with one call that hands over ownership:

```cpp
auto window = Window::Create(GraphicsApi::Vulkan, data);
auto backend = window->CreateGraphicsBackend();
// backend->Device, ->GPUResources, ->Renderer
```

The window has to outlive the backend. Members are declared so that destruction order is correct (renderer, resources, device). The renderer only holds references; it does not own the device or the resource manager.

### The platform layer and GLFW

**GLFW lives only in `engine/src/platform/glfw/`.** No public engine header mentions it, the graphics devices don't call it, and the editor and the tests neither include nor link it. What the rest of the engine needs from the OS comes through the engine's own types, so another platform layer, such as SDL, can replace the folder:

- **`Window`** (`crimson/core/window.hpp`) is the public interface: size, title, focus, the events below, the cursor, the clipboard, and `CreateGraphicsBackend()`.
- **`WindowGraphics`** (`engine/src/platform/window_graphics.hpp`) is what a graphics device needs from the window it draws to: the Vulkan instance extensions and surface, and for OpenGL making the context current, the swap interval, swapping buffers and the function loader. The GLFW window implements it next to `Window`, and passes itself to the devices. It exists only in `engine/src`.
- **One helper chooses the API.** `CreateGraphicsBackend(GraphicsApi, Window&, WindowGraphics&)` (`engine/src/graphics/create_graphics_backend.hpp`) holds the one `switch` over the APIs, and the window's own `CreateGraphicsBackend()` calls it. An SDL window would call it the same way.
- **`OSWindowHandle`** names the operating system's own window (an HWND, an X11 `Window`, a `wl_surface*` or an `NSWindow*`), for what has to refer to it outside the engine. The file dialogs use it as the parent of the native dialog.

### Resource management

- Buffers, textures, render targets, shaders and materials are referenced through opaque `Handle<Tag>` values instead of raw pointers. A handle carries an index and a generation, so stale handles are detectable.
- `ResourceManagerBase<Traits>` provides the pools (`Register` / `Get` / `Unregister`); backend traits (`VulkanResourceTraits`, `OpenGLResourceTraits`) define the native types.
- Textures are first-class resources. A `RenderTarget` only references `TextureHandle`s, so any attachment can be sampled by a material or shown in the UI.
- Swapchain images are wrapped as non-owning textures.
- The assets that are drawn have a GPU copy each, made by `GpuAssets` from the asset manager's data (see [Asset pipeline](#asset-pipeline)). The renderer's own buffers are a `GpuMesh`, and `Mesh` is the asset.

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
- A draw is a `DrawItem`: vertex buffer, index buffer, material, its properties, object, view, `ShaderVariant`, an optional `Scissor` and a `BaseVertex`. `PassBuilder::Draw` adds one, `DrawMesh(mesh, materials, object, options)` one per submesh, each with the material at its slot in `materials`. A `PassBuilder` refers to its pass by index, so it stays valid while more passes are added.
- The frame's views are a list like its objects. Every pass adds its `View` to it, and a draw uses that one unless it names another (`DrawItem::View`, `DrawOptions::View`) from `FrameRecorder::AddView(view, viewport)`. A view added with a viewport draws only to that part of the pass's target, clipped to the pass's own area, and a view outside that area draws nothing. That is how one pass draws many cameras, like the shadows. The pass's `Clear` is still for the pass's whole area.
- The renderers sort each pass's draws: opaque ones first, grouped by shader, material and buffers to rebind as little as possible, then transparent ones from the farthest to the nearest. `DrawMesh` sets a draw's `SortDepth` to the squared distance from its view's camera to the center of the mesh's bounds. Meshes that cross each other can still blend in the wrong order, as each sorts as a whole.
- **A pass has a kind.** A `Scene` pass sorts as above, and tests and writes depth. An `Overlay` pass keeps its draws in the order they were recorded, blends every one, and has no depth test or write, with its material deciding the culling. That is for what is drawn on top of a scene, like the editor's UI and later gizmos. It is a setting of the pass rather than a render mode, as a render mode is saved in `.mat` files and offered in the Inspector.
- **A draw can be cut and offset.** `Scissor`, in the same space as the pass's `Viewport`, limits it to a rect of the target, cut to its view's area. `BaseVertex` is added to each index, so many meshes can share one vertex buffer. `ShaderDataType::UByte4Norm` reads four bytes as floats from 0 to 1, for colors packed into a vertex.
- **Frame ids and tables.** Objects, views and material properties are each kept in a `FrameTable<Tag, T>` of the frame, and named by a `FrameId<Tag>`, which is an index into one frame's table. They are distinct types, so mixing them doesn't compile, and a default id is none, which each kind gives its own meaning: the identity transform for an object, the pass's view for a view, and the material as it is for properties. They have no generations and no free list, as the tables start empty every frame.
- **Material properties for one draw.** `FrameRecorder::AddProperties(MaterialProperties)` returns an id that `DrawItem::Properties` or `DrawOptions::Properties` names, like `{ .MaterialOverride = red, .Properties = tint }`. A `MaterialProperties` is a set of values and textures, each named by a `PropertyId` (the hash of its name, as `Shader.PropertyToID` is in Unity), applied on top of what the draw's material has, without making a material. A property the draw's shader doesn't have is skipped. It is not `DrawOptions::MaterialOverride`, which replaces the whole material. The rules for what a property changes are in one header shared by both backends (`engine/src/renderer/draw_material.hpp`): a draw that sets values gets its own copy of its material's uniform block with the values written over it, and a draw with properties binds its own textures. Vulkan allocates one descriptor set for it from a pool, and OpenGL binds the textures to units. Both are sized from the frame before it is drawn, so there is one pool and one buffer for each frame in flight on Vulkan, and one buffer on OpenGL.
- **Buffers and textures can change.** Dynamic and Stream buffers are updated with `UpdateVertexBuffer` and `UpdateIndexBuffer`, as often as every frame, and what a frame draws is what the buffer held when it was submitted. Vulkan keeps `kMaxFramesInFlight + 1` copies of such a buffer for that, and OpenGL orphans the storage. A Static buffer can't be updated. `UpdateTexture` replaces a `TextureRegion` of a texture without mips, and can also be called while recording.
- Each draw indexes a per-frame buffer of object transforms, filled by `AddObject`, and one of views. Both indices reach the shader in the draw's push constant.
- In debug builds `Submit` checks the passes' `Reads`, and logs once when a pass samples its own target or a texture that a later pass writes.
- Vulkan layout transitions and barriers are handled by the renderer, a pass's `Reads` are made readable before it starts; OpenGL needs none.
- The renderer keeps one `FramePacket` per frame in flight (`kMaxFramesInFlight`), and reuses their memory. Frame-in-flight synchronisation (fences, semaphores, per-frame buffers) is internal to the Vulkan renderer.
- The frame's time, `Time` and `DeltaTime`, comes from a `FrameClock` each renderer owns, and reaches shaders through the frame block.

## Window and input

There is one path from the OS into the engine: the window sends events, and everything else is derived from them. `Window::PollEvents` calls the callback the window was created with, once for each event:

| Event | When |
|:------|:-----|
| `KeyPressEvent`, `KeyReleaseEvent` | a key changes, with its `Key`, the `KeyModifiers` held, and for a press whether it is a repeat |
| `TextInputEvent` | a character was typed, which the keyboard layout and the modifiers decided |
| `MouseButtonPressEvent`, `MouseButtonReleaseEvent` | a `MouseButton` changes |
| `MouseMoveEvent` | the mouse moved: its position in window coordinates, and how far it moved since the event before |
| `MouseLeaveEvent`, `MouseScrollEvent` | the cursor left the window, or the wheel turned |
| `WindowFocusEvent`, `WindowResizeEvent`, `WindowCloseEvent` | the window's own changes |

- **One `Key` enum** (`crimson/core/keys.hpp`) names the whole keyboard by what is printed on its keys in a US layout, whatever the layout in use is. The window drops a key it can't name.
- **`Input` is derived from the events.** `Input::OnEvent` keeps which keys and mouse buttons are down and where the mouse is, and `Update()`, called once a frame after the window polled, turns the movement of that frame into `GetMouseDelta()`. It uses no GLFW and no window, so the tests feed it events directly.
- **The cursor.** `Window::SetCursorLocked` hides the cursor and keeps it where it was locked, while the mouse moves on without stopping at the edge of the screen. The mouse move events then report the locked position with the real delta, so a UI never sees the hidden cursor wander (`CursorTracker`, which has no GLFW and is the same for every platform layer). `SetCursorShape` sets what the cursor looks like, and `GetClipboardText` and `SetClipboardText` read and write the clipboard.

## Rendering

`SceneRenderer` renders in linear light. With `SetToneMapMaterial` set, a frame goes through these passes:

1. Shadows
2. Outline mask, if something is selected
3. The scene, into its own RGBA16F target with a depth buffer. Values can go well above 1.
4. Tone mapping, into the target the caller gave it: exposure, then GT7 (or only clamping), then the sRGB encoding
5. Outline, in display colors, so it stays the color it was set to

Lights are kept in a GPU buffer, in the style of glTF's `KHR_lights_punctual`, and there can be any number of directional, point and spot lights. What the default shader does with them, and what colors and intensities mean, is in [shaders.md](shaders.md).

### Shadows

`BuildShadowViews` assigns tiles of one depth atlas to the lights with `CastsShadow` set: one for a directional or spot light, six for a point light. One pass draws them all: it clears the atlas, and each shadow view is a view of the frame with its tile as the viewport, which the casters are drawn with. So the atlas is the only limit on how many lights are shadowed, and every caster is drawn once for every view, as nothing is culled per view yet. Shaders pick the tile through the light's `ShadowIndex`. Shadows are filtered with PCF, and the filter size is one constant shared by C++ and the shader. A point light's six faces are rendered slightly wider than 90 degrees, by that filter size plus a texel, and the face is chosen from the point the lookup projects, so filtering across a seam between faces stays in shadow. The default atlas is 4096x4096 with 1024 tiles. Lights that don't fit in the atlas log a warning and stay unshadowed. Directional lights cover one fixed area of the world, there are no cascades yet.

### Materials of a slot

A renderer's `MaterialAssets` hold the ids it chose. When it draws, an empty or absent entry draws `engine_materials::Default` (`engine/materials/M_Default.mat`). A chosen material that is missing, or exists but has no GPU copy (a broken shader or file), draws `engine_materials::Missing` (`engine/materials/internal/M_Missing.mat`), an unlit magenta one, in every pass, so a broken reference shows and nothing is left out. `SceneRenderer` asks `GpuAssets::Get` for each slot's material by id every frame, and `Get` gives the missing one for what isn't there. The default material is an engine asset, so `SceneRenderer` resolves its id once and caches nothing against `AssetDatabase::Version()`. What fills a renderer's materials when its mesh is assigned is described under [Companion assets and defaults](#companion-assets-and-defaults). The tone map and outline materials are held by id too, and set up again in `Record` when their lookup gives a new handle.

### The selection outline

`SceneRenderer` can outline an entity and its children: their meshes are drawn into a mask, and a pass over the whole screen colors the pixels next to it. The color comes from `engine/materials/internal/M_Outline.mat`. Drawing the selection a second time is costly on large meshes; #60 moves it to the stencil buffer.

## Scenes

Scenes are built on [EnTT](https://github.com/skypjack/entt). `Scene` holds an EnTT registry (in `SceneEntities`, with the hierarchy) and the scene's settings, and `Entity` is a small handle to one of its entities:

```cpp
Entity parent = scene.CreateEntity("Lights");
Entity light = scene.CreateEntity("Sun", parent);
light.AddComponent<LightComponent>().Type = LightType::Directional;
light.GetComponent<TransformComponent>().Position = { 0.0f, 8.0f, 0.0f };

scene.SetParent(light, {}); // back to the top level, it stays where it is in the world
```

| Component | Contents |
|:----------|:---------|
| `NameComponent` | name and an active flag, which also disables the children |
| `TransformComponent` | position, rotation in degrees and scale, relative to the parent |
| `RelationshipComponent` | parent and ordered children |
| `LightComponent` | type, color, intensity, range, cone angles and whether it casts a shadow. It points along its transform's -Z axis. |
| `MeshRendererComponent` | mesh and material assets, and whether it casts shadows |

Every entity has the first three, and the others are optional. Meshes and renderers share one component because there is only one kind of renderer so far. It can be split when something else needs a mesh, such as skinned meshes.

### Components

What scene files know of a component, they know from its registration in `ComponentRegistry`, which the asset manager owns (`AssetManager::Components`), built on its `AssetDatabase`. A `ComponentType` has a stable id that files use, a name, and its fields. A field has a key, a label and a tooltip, and what it is comes from the C++ type of its member: nothing else says whether it is a number, a color or an asset. It also knows how to add, get, remove, copy and compare the component on an entity, and what the editor does with it: its icon, its presets, and which assets can be dropped on it. Fields are read, written and drawn through their value type's `FieldTraits`, so code that works on components in general, such as saving and the Inspector, never names a C++ type.

A C++ component registers with `ComponentRegistry::Register<T>` (`component_builder.hpp`, which only registration code includes). The fields are declared with a `FieldBuilder<T>` (`asset_manager/field_builder.hpp`), which the `ComponentBuilder` holds and which the documents of assets use too (see [Asset pipeline](#asset-pipeline)). It has one `Field(key, label, &T::member, hints, options)`, and the member's type decides the rest: a field of a type that has no `FieldTraits` doesn't compile, and neither do hints that are another type's.

```cpp
auto renderer = registry.Register<MeshRendererComponent>("meshRenderer", "Mesh Renderer");
renderer.Icon("box")
    .Field("mesh", "Mesh", &MeshRendererComponent::MeshAsset, { .SpawnsFrom = true })
    .WhenAssigned(&MeshRendererComponent::MeshAsset, MeshDefaults)
    .Field("materials", "Materials", &MeshRendererComponent::MaterialAssets,
           { .Element = { .DropTarget = true }, .Entries = MaterialSlots })
    .Field("castsShadows", "Casts Shadows", &MeshRendererComponent::CastsShadows)
    .Preset("3D Object", "Cube", [](MeshRendererComponent& component, const AssetDatabase& assets) { /* sets its mesh */ });

registry.RegisterRuntime("health", "Health").Field("max", "Max", int32_t{ 3 }).Field("title", "Title", std::string("Guard"));
```

- **Value types** are what a field is. `FieldTraits<V>` (`field_traits.hpp`) says for one type how it reads and writes JSON, which assets it refers to and how it is drawn, written out once for each: `bool`, `int32_t`, `float`, `glm::vec3`, `Color` (linear RGB, as distinct from a vector), `std::string`, `EntityID` (the persistent id of a scene's entity, as distinct from an `AssetID`), every enum (through `EnumNames<E>`, which lists its keys and labels next to the enum, so they are stored as the key), every `TypedAssetID<T>`, `std::vector<V>` and `std::map<std::string, V>` of any of them, and a material's `MaterialPropertyValue`. There are no per-field codecs and no variant of values. `native_components.cpp` registers Transform, Light, Camera and Mesh Renderer; Name, Relationship, Scene Instance and Instanced are part of what a node is rather than components a file lists. `ComponentRegistry::Find<T>()` finds the type of a C++ component.
- **Runtime components** have no C++ type, like those a script will define (#36). Their values are a `RuntimeComponent`, a list of `RuntimeValue`s (a `bool`, `int32_t`, `float`, `glm::vec3`, `Color`, `std::string` or `EntityID`) in a pool of the scene's named after their id, and each `Field` of `RegisterRuntime` takes the value it starts as, whose type is the field's. Runtime state, such as physics or a script's VM, never lives in an asset or in a scene: whatever runs the scene owns it and follows the components, as `GpuAssets` does.
- **Hints and options of a field:** the hints are the value type's own: `NumberHints` (`Range`, `Speed`), `Vec3Hints` (the same and `Uniform`, for a vector that can change along all axes together), `AssetHints` (`SpawnsFrom`, `DropTarget`), and `ListHints` for a `std::vector<V>`, which has `Element`, the hints of its entries, and `Entries` for a list whose entries follow another of the component's assets, like a mesh's material slots: one `ListEntry` per entry, with its label and what it draws while empty. A type with nothing to hint takes `{}`. Every field can also have `FieldOptions` with `Tooltip`, shown after its row, and `VisibleIf` for what only matters with the component's other values.
- **What the editor does with a component:** `Icon` names a Lucide icon, which can depend on the values. `Preset` adds a way to set it up to the Create menu, under the menu name it is given. `SpawnsFrom` makes an asset dropped in the Scene view an entity with the component, and `DropTarget` sets it on the entity under the mouse. The editor draws a value with the widgets it gives `FieldTraits::Draw` as a `FieldWidgets` table (`MakeFieldWidgets`), so the engine decides which widget a type uses, and everything that is ImGui stays in the editor.
- **Hooks:** `Constrain` keeps fields consistent. `WhenAssigned(&T::member, fn)` runs when the editor gives that field a value, such as the mesh renderer's that fills its materials. A component holds asset ids only, so nothing has to be updated after an edit: `ApplyPreset` just sets fields. `AssignField` runs after a field was set the way the editor does: it loads what the entity's components refer to (`LoadComponentAssets`), runs the field's hooks, loads again, then `Constrain`. The Inspector and `AssignAsset` use it; reading a scene and undo don't, so what a hook sets is set once, when the user chooses. `AssignAsset` loads the asset, sizes a list to its `Entries`, then calls `AssignField`.
- `CopyComponent` works on any registered component, and so do `ComponentType::Copy` and `Equal`, which `CopyEntity`, `OverwriteEntity` and `SameEntity` (`entity_copy.hpp`) are made of.

In the editor, the Inspector draws each registered component an entity has from its fields (`DrawComponentFields`): a row per visible field, by its type, that resets to its default (a field says it can't be, like a material's shader, with `Resettable = false` in its hints). A list is a header row with its name and its size, which folds it, and its entries under it, with the fold arrow in the gutter so the name lines up with the other labels, and the entries' labels set in under it. An asset field is drawn by `AssetField`. Assets are drawn the same way, through the view of their type: see [Asset types](#asset-types). No component has a look of its own, so a new one gets the same rows, entry names and uniform toggle by registering them. **Add Component** lists the types that can be added, and a component the editor doesn't know shows as a line that says it is kept. Icons come from `ComponentIcon`, which the Hierarchy uses too.

A camera looks along its -Z axis from its entity's position, like a light, and is either perspective (a vertical field of view) or orthographic (a size, which is half the height of the view in world units). `ComputeCameraView` (`scene_camera.hpp`) gives its view, projection and position for an aspect ratio and the entity's world matrix, with the scale left out, using the same clip space as the editor camera. `FindMainCamera` resolves the scene's main camera: the one its settings refer to while it is active and has a camera, otherwise the first active one in hierarchy order, otherwise none.

The renderer, picking and the camera still use the C++ types directly, as they are what the components are for rather than ways to edit or save them.

`SceneRenderer` turns a scene into a frame: it gathers the active lights into `FrameLighting`, looks up every active renderer's mesh and materials by id each frame (so a reloaded mesh or a material made again shows at once), gives it an object transform, and records the passes under [Rendering](#rendering).

### Scene files

A scene is saved as a `.scene` asset: readable JSON with the entities nested the way they are in the hierarchy, and the scene's ambient light, main camera, exposure and tone mapper (`SceneSettings`, a member of `Scene`). The scene is its own asset kind, `AssetTraits<Scene>`, and its own document: reading a file fills a `Scene`'s registry directly, through the component registry, and saving writes from it. There is no second copy of a scene in between, and nothing compares copies: the registry is the live scene and the only thing that is edited. `FieldTraits<SceneEntities>` (`scene_file.hpp`) is how the entities are read and written, and `scene_files::GiveNewIds` and `New` are the helpers a new scene uses.

```json
{
  "version": 1,
  "environment": { "ambient": [0.05, 0.05, 0.05], "exposure": 2.5, "toneMapper": "gt7" },
  "mainCamera": "13e89c50-ba3f-4a4d-8a9a-2c6fae5a2c75",
  "entities": [
    {
      "id": "832eb400-7f79-4c6e-b137-fb0299430230",
      "name": "Floor",
      "position": [0, -0.5, 0],
      "meshRenderer": { "mesh": "meshes/floor.obj", "materials": ["materials/floor.mat"] },
      "children": []
    },
    { "id": "939c2b44-976e-4d65-abd6-c68fabe85a90", "name": "Crate", "position": [2, 0, 0], "instance": "scenes/crate.scene" }
  ]
}
```

Every entity has an id, which stays the same across loads. The entities of a hand-written file that have none get one written into the file when it is imported, and the ids are kept in memory when that write fails, which is logged. As with entity ids, a reference whose guid is absent, unreadable or stale but whose path finds its asset gets that asset's guid written in when the file is imported. The engine's own scenes have their ids checked in.

`mainCamera` is the id of the entity that is the scene's main camera, and is left out while none is chosen. A file without it, as older ones are, loads as none chosen, and an id with no entity keeps its reference, so that undoing a delete makes it work again.

`CopyEntity` and `OverwriteEntity` (`entity_copy.hpp`) copy one entity, with or without what is under it, through the registry's types, which undo uses and an instance does to get its scene's entities. `SameEntity` compares two, ignoring what is worked out from them (the world transform and whether it is active in the hierarchy), which are never saved or counted as an edit.

A new scene is the template `engine/scenes/internal/SC_NewScene.scene`, which has a sun, read from its file with every entity given an id of its own (`scene_files::New`), so the template itself is never loaded.

There are no prefabs, as any scene can be used inside another one as an instance. An instance is an entity with the other scene's roots as its children. Its own name, transform and active flag are saved with it, while what is under it is copied from the other scene when the scene opens (`ExpandSceneInstances`), and can't be changed from here. The other scene is loaded because an instance is a reference. There are no per-instance overrides yet (#20). A scene that would end up containing itself can't be dropped in, and one written that way by hand leaves that instance empty.

Each component is a key of its entity, by its type's id, with its fields by their keys. A field the file doesn't have gets its default. The transform is a component like the others, but a type can be part of the node (`PartOfNode`), which puts its fields among the node's own keys (`position`, `rotation`, `scale`). The ids of components can't be one of those keys, or `id`, `name`, `active`, `instance` or `children`. A component whose type isn't registered, such as one from a script that isn't loaded, is kept as it was: on the entity in `UnknownComponents`, and written back the same when the scene is saved. A scene is read when it is loaded, so a component that is registered before then is read as registered. When a referenced asset moves, the references in the asset fields of the registered components are updated.

Hand-written references can be plain paths. Saving writes both the id and the path, and an empty material slot stays empty in the file and draws the default material. A reference that can't be found is logged, and is gone once the scene is saved again. A file that can't be read, including one from a newer version, imports as nothing and opens no scene at all, so that saving can't overwrite it.

## Asset pipeline

Assets are plain data in memory. `AssetManager` only finds the assets of the project and of the engine when it opens, imports one when it is loaded (with what it refers to: opening a scene loads its meshes, their materials and those materials' shaders and textures), and again when one of its files changes, and knows nothing of the GPU. Nothing else loads, drawing included. `GpuAssets` makes the GPU copy of each asset that is drawn, and is the only code that creates or destroys the GPU resources of assets. What changed goes from the first to the second as sets of ids, once a frame, and nothing is pushed through callbacks.

```mermaid
flowchart TD
    AM[AssetManager] --> DB[AssetDatabase]
    AM --> CR[ComponentRegistry]
    AM --> Cache[ImportCache]
    AM --> Tr["AssetTraits of each kind"]
    Tr --> FB[FieldBuilder]
    GA[GpuAssets] -->|TakeChanges, Find| AM
    GA --> Res[GpuResourceManager]
    SR[SceneRenderer] -->|Get| GA
    Ed[Editor panels] -->|Edit, Save, Reimport| AM
```

| Piece | Its one job | Depends on |
|:------|:------------|:-----------|
| `AssetDatabase` (`AssetManager::Database()`) | which assets exist, where, and of what type: the records, the path index, the file types, the engine's renames, the missing references and the `.meta` files | `asset_id`, `asset_types`, `meta_file` and the engine's resources |
| `ComponentRegistry` (`AssetManager::Components()`) | the kinds of components scene files know | `const AssetDatabase&` |
| `FieldBuilder<T>` (`field_builder.hpp`), `FieldTraits<V>` (`field_traits.hpp`) | declares a struct's fields, for components and for the documents of assets, and describes each value type once: its JSON, its references and how it is drawn | `FieldInfo`, the database for references |
| Documents (`asset_references.hpp`) | read, write and walk a document by its fields: references and ids | the fields, the database, the component registry |
| `AssetTraits<T>` (`asset_traits.hpp`, `assets/`) | everything about one kind of asset | the kind's own struct |
| `ImportSource` | what an import reads: its file, other files as dependencies, the import cache | the cache |
| `AssetManager` | imports, keeps and saves the assets, and keeps what changed | all of the above |
| `GpuAssets` (`gpu_assets/`) | the GPU copy of each shader, texture, material and mesh | `AssetManager`, `GpuResourceManager` |

### Kinds and traits

The engine has a closed list of kinds: `Texture`, `Mesh`, `Shader`, `Material` and `Scene`, each a plain struct in `assets/<kind>.hpp` with its `TextureID`, `MeshID` and so on. Games don't add kinds. A kind's `AssetTraits<T>` specialization says all of it:

| Member | |
|:-------|:--|
| `Name`, `Extensions` | what its files are called in a `.meta`, and the file types it takes |
| `Document`, `Stored` | the plain struct that is saved, and where: `Meta` keeps it in the `.meta`'s `settings` (a texture's `TextureSettings`, a mesh's `MeshSettings`, a shader's empty `ShaderSettings`), `Asset` makes the file itself the document (a material, a scene, which is its own document) |
| `Fields(FieldBuilder<Document>&)` | the document's fields, with the same `Field` as a component's. That one list drives saving and loading, walking the references (to update them after a move, and to fill missing guids), and the Inspector: the import settings of an imported kind and the fields of a data kind such as a material both come from it. A document can also have a `std::map<std::string, V>` (a material's properties and textures by name) and `In`, which declares the fields of a member struct, where a dot in a key nests it in the file (`environment.ambient`). |
| `Import(document, ImportSource&)` | makes the asset from its document, which it is given by value (a scene's can't be copied), reading whatever else it needs through the source. Errors are logged and give nothing. |
| `DocumentOf(asset)` | the document of an asset, for saving and for editing its settings. An imported asset carries its settings, which its GPU copy needs anyway. |
| `Companions(asset, info, manager)` | the files an import makes besides the asset, which only a mesh has. **Temporary:** today's behavior carried over until companions are redesigned. |

Every kind is imported the same way: `ImportOne<T>` reads the document from where it is `Stored`, writes into it what it lacks to stay the same across imports (an entity's id, the guid of a reference found by path), reads it through the fields (`documents::Read`), and calls `Import`. There is no other path for any kind. `Import` of a scene refuses a version newer than the editor reads, and of a texture decodes the image, so a texture holds its pixels, a mesh its vertices and indices, and a shader its SPIR-V and interface; the GPU copy is `GpuAssets`'. An asset that is loaded is imported with what its fields refer to (`ForEachReference`), recursively, and one that already has a record isn't imported again.

An import that fails is logged once, keeps the last version that imported, and isn't tried again until a file it read changes.

### ImportSource and dependencies

`Import` reads through its `ImportSource`: `Read()` is its own file (or the engine resource), `Read(path)` is another file, such as an `.mtl` or a shader include. Every file read that way is recorded as a dependency, also when it wasn't there, as making it changes the result. The manager keeps each asset's files with their times (`ImportRecord`), and `ReimportChanged` imports again the assets whose files changed, appeared or vanished, in path order. So editing an `.mtl`, a shader include or the image itself imports again what read it. An asset with unsaved edits is left as it is, with a warning. The shader compiler never opens a file: `shader_compiler::Compile` takes a `ShaderIncludeReader`, which reads through the source. The editor calls `ReimportChanged` twice a second.

`FindCached` and `StoreCached` are the `ImportCache`: an import gives it a key that it builds itself from everything that decides the result, and the bytes it made, and finds them again by that key. The cache is in memory for the process, shared by every cache, and in `<folder>/<kind>/` on disk. The files have a checksummed header, are written to a temporary file of their own and renamed, and one that is broken or old is a miss. An entry also lists the files its import read, each with where it came from and a hash of its contents, or that it wasn't there: those are checked on every hit, so a changed file is a miss, and so is one that appears where there was none. The manager chooses the folder: `.crimson/cache/` in the project's data folder for what comes from the project, and the user cache folder for the engine's own assets, as every project uses them. Nothing removes old entries.

Shaders use it, as glslang and SPIRV-Tools take most of the time of opening a project. The key is a hash of the shader's name, its source, the compilers' versions, their settings and the optimizer passes, and the shader format. The entry holds the stages and their interface SPIR-V, and every include the compile read is a dependency, with an engine header also depending on the shader's folder not having a file of that name. Annotations aren't stored, so the warnings about ones that can't be understood show up every time.

### The asset manager's API

Storage is a written-out `std::tuple` of `AssetMap<T>` (`std::unordered_map<AssetID, T>`), one line for each kind. Where the kind is known, ids carry it (`TypedAssetID<Texture>` is a `TextureID`), so a material's shader can't be given a texture, and ids of different types don't compare. One turns back into a plain `AssetID` by itself, and a plain one becomes a typed one by `As<T>(id)`, which checks its type. A reference that is missing keeps the type it was read as.

- `Load<T>(path)` finds an asset by its path, with a warning if there is none or it is of another kind, and loads it. `Load(id)` imports an asset that has no record and everything its fields refer to, recursively, and loading a loaded asset again loads what it gained since (the editor does after a change to the open scene). An asset that failed to import isn't tried again until a file of it changes. `Get(id)` gives a `const T&` and asserts that there is one, and `Find(id)` a `const T*` that is null for an invalid or removed id, one of another kind and one that isn't loaded. It costs a hash lookup by id, so drawing can ask every frame, and never loads. The reference is valid until the assets change, so keep the id.
- `Edit(id)` gives a `T&`, the only way to change an asset: it is marked changed, and unsaved until it is saved or imported again. Unsaved is a mark, so nothing is compared or kept as it was: an edit that is changed back counts, unless whoever knows it is as stored again says so with `MarkSaved(id)`, which the editor does when undo goes back to the step it was saved at. Everything changes in memory only, and the file changes on `Save(id)` or `SaveAll`. Saving an asset whose document is in its `.meta` (a texture, a mesh) imports it again, as what it is depends on its settings.
- `StoredDocument(id)` reads the document as it is stored, with the default for what the file lacks, for what shows an asset's settings without loading it (the thumbnails). `Reimport(id)` imports it again from its file, which discards what was edited and not saved, and `Revert` is the same. `Create<T>(path, document)` makes a file for a kind whose file is its document, and `CreateFile<T>(path, text)` a source file such as a new shader. `WriteDocument` and `ParseDocument` are the text of a document without a file, for a recovery copy.
- `TakeChanges<T>()` gives the ids that were added, changed (imported again, or edited) and removed since the last call, by kind, and clears them. `GpuAssets` is the one caller.
- `Refresh`, `Rename` and `Delete` change files. Refresh finds what is new, and what is back with its `.meta` after it went away, and removes what is gone. What is new is loaded when it is used. A rename or a move also updates the references to the asset in the files that name its path.
- **The kinds are folded over in two places only:** `ForEachKind(f)` calls `f(std::type_identity<T>{})` for each kind, and `Visit(id, f)` finds the kind of a plain id and calls `f(TypedAssetID<T>)`. They are for the untyped edge: the file watcher, saving all, the editor's actions on a selected asset and project loading. They are never used in game code, the renderer or per-frame code, where the kind is known.

Every file the manager writes (assets, new files, updated references and `.meta` files) goes through a temporary file next to it that is then renamed over it, so a write that fails halfway leaves the old file. A `.saving` file left by a crash isn't picked up as an asset. A file's id lives in the `.meta` written next to it, so those belong in version control. An id is a random 128-bit GUID (UUID version 4), written in its canonical text form. An engine resource has no `.meta`, so its id is the version 5 UUID of its path in a fixed namespace (`kAssetPathNamespace`), and so is the id of a missing reference written as only a path. A file moved along with its `.meta` keeps its id.

A reference to an asset that isn't there, because its file is gone or was deleted, keeps its id and path: it is saved as it was, shows as missing in the Inspector, and works again once the file is back. A reference whose guid is unreadable or stale warns, and is repaired from its path when the file is imported. `AssetDatabase::Version()` changes when assets are added, removed or renamed, for whatever caches something worked out from what exists, like the Assets panel's tree.

### GpuAssets

`GpuAssets(AssetManager&, GpuResourceManager&)` maps the ids of shaders, textures, materials and meshes to their GPU copies, which it makes from what the manager imported (`Upload` for each kind), and the editor owns it beside the `SceneRenderer`, which asks it for what it draws. `Get(ShaderID)`, `Get(TextureID)`, `Get(MaterialID)` and `Get(MeshID)` only read, and give a fallback for what isn't there: an invalid handle for a shader or a texture (the backend's white one is used for a texture), the missing material for a material, and an empty `GpuMesh` for a mesh. A kind is a GPU asset when `GpuAssets` has a `Get` for it, and nothing else says so.

`Sync()` runs once a frame before recording, between frames, and takes the changes in the order the kinds are made from each other:

1. Shaders and textures are made again for what was added or changed.
2. Materials whose shader was made again are made again (those whose shader is gone have none, and draw as the missing one), and the slots that use a texture that was changed, removed or added point at the new one, or at the shader's empty one. A material that was only edited is updated in place with the same handle, and one whose shader changed is made again.
3. Meshes are uploaded.
4. The handles that were replaced are destroyed last, in the order materials, meshes, textures, shaders, so nothing refers to what is gone.

An asset that doesn't upload is logged, and leaves its id without a GPU copy, so `Get` gives the fallback. Destroying `GpuAssets` frees every copy, the materials before what they use. The resource manager still waits for the GPU when it destroys something. An edit never touches the GPU by itself: the panels edit in the middle of a frame, and the GPU's copy changes at the next `Sync`.

Importing an `.obj` makes a material for each material in its `.mtl`: `materials/<material>.mat` next to the mesh, as the mesh's companions (see [Companion assets and defaults](#companion-assets-and-defaults)). Assigning the mesh to a renderer fills its slots with them, and **Apply** under the mesh's Import Settings, or the **Reimport** item in the Assets panel, makes the ones a project didn't have, such as a material the `.mtl` gained. Each is a material on `S_Lit`:

| `.mtl` | Material |
|:-------|:---------|
| `map_Kd` | `ColorMap` |
| `Kd` | `Color`, only without `map_Kd`, as exporters write a gray there that would darken the texture |
| `norm`, else `map_bump`, else `map_Disp` | `NormalMap`, with sRGB turned off on the texture |
| `Pr`, else `Ns` | `Roughness`, from `Ns` as `1 - sqrt(Ns / 1000)` |
| `Pm` | `Metallic` |
| `Ke`, `map_Ke` | `EmissiveColor`, `EmissiveMap` |
| `d` between 0 and 1 | transparent, with `d` as the alpha. A `d` of 0 is ignored, as exporters write it for opaque materials. |
| `map_d` | cutout, cut by the color texture's own alpha, as exporters give the mask separately even when the color texture has it |

Texture paths are relative to the `.mtl`, and one that isn't there is logged and left empty. What `S_Lit` has no slot for, such as `map_Ks`, is logged and left out. A value at the shader's default isn't written.

`.mat` files can also set `"renderMode"` (`"opaque"`, `"transparent"` or `"cutout"`) and `"cull"` (`"back"`, `"front"` or `"none"`), which default to opaque and back. Transparent materials are alpha blended using the alpha the shader outputs, don't write depth, and draw after opaque ones in the order they were submitted. Cutout materials draw like opaque ones, but where the alpha is under the shader's `AlphaCutoff` there is nothing.

The shadow passes and the selection outline's mask only need depth, so they draw each mesh with its own material in `ShaderVariant::Depth`: its shader's `VSMain` and, if it declares one, its `PSDepth`, drawn as opaque. That is how a cutout's holes, or a shader that moves vertices, show up in its shadow. `shader_compiler::Compile` puts `PSDepth` in `ShaderBinary::PixelDepth`. Each backend makes a depth version of every shader from it: on Vulkan a pipeline with `GraphicsPipelineInfo::Variant`, and on OpenGL a second program, with only the vertex stage where there is no `PSDepth`. The outline mask is the outlined meshes' depth, which `S_Outline` reads as covered where it is under 1.

### Companion assets and defaults

Importing some files makes other files, and assigning some assets to a field sets other fields. Both are one mechanism, used so far by meshes and renderers: importing an `.obj` makes the materials of its `.mtl`, and giving a renderer that mesh fills its material list with them once, instead of any lookup at draw time.

**Companions** are made from the traits: `AssetTraits<Mesh>::Companions(mesh, info, manager)` returns a `CompanionFile` for each one: a `Name` (what the source calls it, such as the `.mtl` material's name), its `Type`, its `Path`, and a `Make()` that gives its text and the `LinearTextures` it uses, the textures a normal map needs sRGB off on (`MakeTexturesLinear` saves their settings). It runs outside any import, so it can look at other assets: the `.mtl` materials skip values that are `S_Lit`'s defaults, which needs the shader. `Make` is only called for a file that will be written, so one that exists already costs no `.mtl` conversion. The textures belong to their companion, so they change only when it is made. Companions are temporary as they are: they carry today's behavior over until their redesign, and the traits' `Companions`, `LinearTextures` and `MakeTexturesLinear` go with it.
- **When:** the manager makes them, for the assets a scan gave a new id (`AssetScan::Added`, from the construction scan and from `Refresh`) and for the asset `Reimport` ran on, after the assets are imported. For a new file that means loading it, as its kind says what its companions are. A project that already has its `.meta` files is not touched when it opens, as nothing in it is new.
- **Where they are recorded:** in the source's `.meta`, as an optional `"companions": [ { "guid": ..., "name": ... } ]`, which is `AssetInfo::Companions` (`AssetInfo::Companion(name)` finds one) and is written by `AssetDatabase::SetCompanions`. It is not in `settings`, so editing those can't drop it, it is left out of a `.meta` that has none, and an older `.meta` reads as having made none. An entry that can't be read is skipped with a warning and doesn't cost the asset its id.
- **Reimport rules:** a name that is recorded is never made again, so a deleted file stays deleted and an edited one is never overwritten, while a new name (the `.mtl` gained a material) is made. A file already at a companion's path is linked, not overwritten, if it is an asset of that type, which links the `materials/<material>.mat` files an earlier version of the editor made. A file there that isn't an asset, or is of another type, is left alone with a warning. Companions are linked by guid, so they can be moved and renamed. Engine meshes have none.

**Defaults on assignment** are set by a component's `WhenAssigned` hook for a field (`ComponentType::Assigned`). `AssignField` sets a field the way the editor does and then runs its hooks, and the Inspector (`DrawComponentFields`) and `AssignAsset` (an asset dropped on an entity, or one it spawns from) both call it. Reading a scene and undo don't, so the defaults are set once, when the user chooses, and the editor records the entity before the edit, which makes it undoable.
- The mesh renderer's hook (`MeshDefaults`) sizes `MaterialAssets` to the mesh's slots and sets each to the mesh's companion of that name, replacing what was picked. A companion that was deleted, or isn't a material, leaves its slot empty. With no mesh, or one that fails to load, it leaves the list as it is, so clearing the field by mistake loses nothing. Whether a mesh's materials are defaults or overrides isn't decided here; that is for the companions' redesign.
- The presets set the mesh directly and don't run it, which is fine as the engine's meshes have no companions.
- Existing scenes with empty slots are not filled when they are read. That would be the old fallback under another name, and reading would depend on companions. Such a slot draws the default material until the mesh is assigned again.

**What a slot draws** is the material chosen for it. An empty or absent entry draws `M_Default` and a material that is missing or fails to load draws `M_Missing`. There is no other fallback.

One asset is one file and one `.meta`, and a companion is for something the user edits, so it is a real file. A model with parts that aren't edited (extra meshes, animations, skeletons, the textures embedded in a glTF or FBX) would become sub-assets instead, addressed by the parent's guid and a name, such as `{ "guid": ..., "sub": "Wheel" }`, and recorded in the `.meta` next to `"companions"`. Nothing builds them until an importer needs them, and nothing here blocks it.

### Engine assets

The engine's own shaders, materials, meshes and scenes live in `engine/resources/` and are bundled into the executable (`crimson_embed_resources`, in `cmake/`). They are always available under `engine/`, read-only and with the same ids in every project, so a project's material can use `"shader": "engine/shaders/S_Lit.hlsl"`. They are named with a prefix for their kind (`S_` shaders, `M_` materials, `SM_` meshes, `T_` textures, `SC_` scenes). Whatever is under an `internal/` folder, of any kind, is left out of the asset picker and the Assets panel: the shaders and materials only the renderer uses, for tone mapping, shadows and the selection outline, and the scene a new one is copied from. The picker lists the rest, marked as the engine's, and the Assets panel shows it only with **Show Engine Content**, under an Engine root apart from the project's folders, and a project can't have a folder of its own named `engine`. A renamed engine asset can get a line in `kRenamedEngineAssets` (`engine_renames.hpp`): what was saved with its old path or id still finds it, through any later renames too, and opening a project writes the new path into its `.mat` and `.scene` files.

The built-in meshes are sized like Unity's: `engine/meshes/SM_Cube.obj` (1 m), `SM_Sphere.obj` (1 m across), `SM_Cylinder.obj` and `SM_Capsule.obj` (2 m tall, 1 m across), `SM_Plane.obj` (10 m, facing up) and `SM_Quad.obj` (1 m, facing +Z). `tools/generate_primitives.ps1` makes them, so a change goes there and the script is run again.

The embedded files are kept in Git LFS, like the editor's, and CI pulls `engine/resources/`, `editor/resources/` and `editor/ui/resources/` from LFS before building.

## Editor

`EditorApplication` owns what lives for the whole run (window, graphics backend, input, the recent projects and the user's settings) and shows one `AppMode` at a time. Modes are only swapped between frames, so a mode can free its GPU resources when it is destroyed.

- `ProjectManagerMode` - shown on start. Lists the recent projects, and creates, imports or opens one. `--project <folder>` skips it.
- `ProjectSessionMode` - the editor with one project open. Its `ProjectSession`, scene renderer and panels all live and die with it, and **File > Close Project** goes back to the project manager. The session holds the project's document without a window or a GPU: the asset manager and the assets' edits, the scene and its settings, undo, what is selected, saving, closing and the recovery copies. The mode draws it, and the dialogs ask it what to do.

A project is a folder with a `project.crimson` file and an `assets/` folder. It opens on the scene that was last open, or on its first one, and one with no scenes gets a new `scenes/main.scene`. `project.crimson` holds the project's name and version, which opening it reads with no assets, and a `settings` section that `project_settings::Read` reads once the assets are there. Its references are read and written like those in asset files, so they follow a moved asset and are kept as missing when their asset is gone. For now the only setting is the main scene, the one a built game starts with, set in **Edit > Project Settings**. It is separate from the scene the editor opens, which stays per user. Opening a project also copies the engine's shader headers into its data folder and lists them in `shadertoolsconfig.json`, so code editors with HLSL Tools find them. The data folder also holds `cache/`, what importing the project's files made, and `recovery/`, copies of unsaved scenes.

### How the UI is drawn and fed

**The engine doesn't link ImGui and has no UI concepts.** The editor's UI layer (below) owns the ImGui context, and `EditorApplication` holds it as one `ui::Host`, made once the window and the backend are final. It is destroyed before them, with the context last. Inside the layer there are two classes of glue, which nothing outside it can see:

- **`ImGuiPlatform`** turns the window's events into ImGui's input events, and keeps the display's size, the time of the frame and the mouse cursor ImGui wants up to date before each `ImGui::NewFrame()`. ImGui's clipboard is the window's. Nothing in the editor reaches into GLFW.
- **`ImGuiRenderer`** records ImGui's draw data as an `Overlay` pass, through `GpuResourceManager` and `FrameRecorder` like any other code. It has one material, made from `editor/ui/resources/shaders/S_ImGui.hlsl`, for all of the UI, and each draw sets its texture with `MaterialProperties`, so there is no material for each texture. Its vertices and indices go into Stream buffers updated every frame, and each ImGui clip rect is the draw's `Scissor`. ImGui's own textures, the fonts, are kept as engine textures: it makes and updates them from the requests ImGui puts in its draw data (`ImGuiBackendFlags_RendererHasTextures`).
- **An `ImTextureID` is a `TextureHandle`.** The layer converts between them (`imgui_convert.hpp`), so showing a render target or a texture asset needs no registering, and a texture can be destroyed without telling ImGui first.

A frame is the mode's `Record`, then `Host::Build`, which starts the UI frame, calls the mode's `DrawUI` and renders it to draw data, and then `Host::RecordPass`, which records that draw data as the UI pass.

### The UI layer

`EditorUI` (`editor/ui/`, headers under `crimson_editor/ui/`) is a static library, and the only code in the editor that knows ImGui and ImGuizmo. They are `PRIVATE` to it, so a panel or a mode that includes `<imgui.h>` doesn't compile, and neither precompiles it. Tests may link ImGui, as they test the layer and its glue. This is how Unreal keeps Slate in modules of their own, and Godot's `editor/` is apart from `scene/gui`. Its parts:

- **Panel framework:** `Panel`, `PanelInfo`, `Workspace` and `Command`, below.
- **Vocabulary:** what panels and modes draw with, in the layer's own types (`ui::Color`, `ui::Rect`, `glm` vectors) and none of ImGui's. `widgets.hpp` (text, buttons, fields, a search box, combos, selectables, tree rows, tiles), `layout.hpp` (`Row`, `TileGrid`, `Region`, `Table`, ids, disabling, fonts, sections, metrics), `menus.hpp` (menus, context menus, popups, modals), `painter.hpp` (shapes, text, icons and images by hand), `drag_drop.hpp`, `gizmo.hpp` (ImGuizmo as one call), `input.hpp` (keys, the mouse and the last item), `window.hpp` and the Inspector's rows in `property_fields.hpp`.
- **Theme, fonts and icons:** the tokens in `editor_theme.hpp`, the fonts and shader in `editor/ui/resources/`, and `icons.hpp`.
- **Host:** `ui::Host` owns the context, the platform glue and the renderer, and applies the theme.

Items drawn in a `Row` share a line. A row only places the items of the window it was started in, so a tooltip or a popup drawn in the middle of it isn't pulled onto its line.

The panels are in the editor, not in the layer, and only use it.

### Panels and menus

Panels derive from `ui::Panel` and are owned by a `ui::Workspace`, which draws the main menu, the dockspace and every open panel into the one frame ImGui builds, which the UI pass records (see above). They share an `EditorContext`, and reach the scene, the assets, their edits, undo and the selection only through its `Session`. A first start builds a default layout, later starts use the one saved in `imgui.ini`, and **View > Reset Layout** restores the default.

- **The descriptor:** a panel passes a `ui::PanelInfo` to `Panel`: its title, an icon, a dock slot, a tab order within the slot, whether it can be closed and whether it is open at the start. The title is the window's key in `imgui.ini`, so it never changes. The slots (`Left`, `Center`, `Bottom`, `Right`, `RightBottom` and `Floating`) are the areas of the default layout, and a panel is docked into its slot's area. The panels are drawn, and so tabbed, by slot and then tab order, never by the order they were added in. A panel a saved layout doesn't know yet docks next to one of its slot. The workspace opens the window and calls the panel's `Draw()` inside it.
- **View:** a toggle with the icon for each panel that can be closed, and **Reset Layout**. Every panel but Scene can be closed. Which panels are closed isn't saved, as ImGui doesn't save it, so they open again on the next start.
- **Commands:** a `ui::Command` has a menu path (`"Edit/Rename"`), a priority, shortcuts, an enabled check and an action. The workspace builds the main menu from them, shows the first shortcut of each, and runs them when their keys are pressed. One given to the workspace is global. One a panel adds with `AddCommand` is scoped: it is in the menu while the panel is open, and its shortcut fires only while the panel has focus. Menus come in the order of their lowest priority and items in the order of theirs, with a separator after a gap of more than 10, as in Unity's `MenuItem`. File starts at 0, Edit at 100 and Create at 200, and View is built by the workspace, last. Context menus stay with their panel, as they depend on what was clicked.
- **Shortcut dispatch:** a chord with Ctrl goes through ImGui's `Shortcut` routing, so a text field that is active keeps the ones it uses (`Ctrl+Z`, `Y`, `A`, `C`, `V` and `X`), while `Ctrl+S` still saves while typing. A chord without Ctrl or Alt, such as `F` or `Delete`, never fires while text is typed. Undo and redo wait until after the frame, like their menu items, as undoing can create entities.
- **Notifications:** `Notifications` shows errors, from anywhere in the engine, and finished saves in the bottom right corner, so they are seen with the Console closed. It reads the same `Logger` the Console does. `ProjectSessionMode` owns it and draws it after the workspace, and clicking a message about a problem shows the Console.

| Panel | What it does |
|:------|:-------------|
| **Scene** | the scene's render target, with an [ImGuizmo](https://github.com/CedricGuillemet/ImGuizmo) gizmo on the selection and a toolbar for its tool and axes. Picking raycasts the meshes' bounds. The toolbar's camera button looks through the selected camera, which stays the one looked through when the selection changes, and pauses the editor camera without moving it. It turns off when that camera is destroyed or loses its component. |
| **Hierarchy** | the entity tree, with search, rename in place and the create menu, which has a submenu for each menu name the components' presets use. Dragging onto an entity reparents, and onto the empty area makes a root. |
| **Inspector** | the selected entity or asset. Entities show their components, drawn from their registered fields (see [Components](#components)), and **Add Component** lists what is registered. An asset is drawn through its type's view (see [Asset types](#asset-types)), in the same sections and rows as a component: a material shows its fields, then its shader's properties and textures. Edits are saved with **Save All** or `Ctrl+S` and undone with `Ctrl+Z` (`AssetEdits`), and an unsaved material is marked with `*`. A list, of a component's or of an asset's, has a header row with its name and how many entries it has, which folds it. Text fields have no limit on their length. A value that can't be changed, like a texture's size or a mesh's triangles, is a greyed text box whose text can still be selected and copied. Grey means only that a field can't be modified, so an engine asset's name is normal text in a field, the picker and the Assets panel, while its fields in the Inspector are greyed. Asset fields, a component's and a material's shader and texture slots, are object fields with a picker button: the asset's icon or thumbnail and its name, and a window with a search box, a list or grid view, **None** and the current asset highlighted (`AssetPicker`). A choice applies at once, Enter or a double-click closes it, and Escape puts back what the field had. The picker closes once the field that opened it isn't drawn any more, and each selection's fields have ids of their own, so a choice never reaches another selection's field. Clicking the name shows the asset in the Assets panel. Assets whose file is their document (materials) have no buttons of their own: they are saved with Save All and `Ctrl+S`. A scene's settings are edited in Scene Settings on the open scene, so its Inspector only says how to open or use it. Imported assets (textures, meshes, shaders) show their settings under **Import Settings** with **Apply** and **Revert**. Changing a setting is an edit of the asset that can be undone, and Apply, which saves and so imports it again, and Revert are enabled while it is unsaved. Meshes and shaders also show their details. The Assets panel's **Reimport** item is for imported project assets and is greyed out for the others. |
| **Assets** | the project's files and the engine's, with a folder tree, a grid, search, and dragging into the Inspector or the Scene view. The create menus list the types that can be made, from their registration. In the Scene view, what a component registered as `SpawnsFrom` (a mesh) makes a new entity, what one registered as `DropTarget` (a material) goes on the entity under the mouse, and a scene becomes an instance. Double-click, and **Open** in the right-click menu, do what the type registered: a scene opens in the editor, shaders in the External Script Editor, textures and meshes in the system's program (`system_shell.hpp`). Files changed outside the editor appear when it regains focus. |
| **Console** | the log, grouped and filtered by level. It can be logged to from any thread: entries wait in a queue until the panel is drawn. |
| **Scene Settings** | what is saved with the scene apart from its entities: ambient light, the main camera (a picker of its cameras, or Automatic, the first active one), and post-processing (exposure and tone mapper) for now |
| **Project Settings** | what is saved in `project.crimson` and shared by everyone on the project, for now the main scene, picked with an asset field. It edits `ProjectSettings` through the session and writes at once, so it isn't undone with `Ctrl+Z`, like Preferences. Opened from **Edit > Project Settings** or **View**. |
| **Stats** | FPS, frame, CPU and wait times, draw calls, triangles, passes and bind counts |
| **Shadow Map** | the shadow atlas |

The Scene view is seen from the editor's own camera (`PerspectiveCamera`, moved by `SceneCameraController`), which isn't part of the scene and is never saved. `SceneView` picks what the view is seen from, rendering, picking, drops and the gizmo all read: that camera, or a scene camera while one is looked through. Looking through only pauses the editor camera, so turning it off puts the view back where it was.

### Asset types

What the editor knows about each type of asset is written once, in `editor_asset_types.cpp`, which fills the `AssetTypeRegistry` (`EditorAssetTypes()`, and `EditorContext::AssetTypes`). Nothing else in the editor switches on the type or lists the types by hand, so a new behavior for a type is added to its registration, and later ones (previews, Duplicate, more thumbnails, the material view inside the mesh renderer) are hooks too. A registration is a fluent `AssetTypeBuilder<T>`, like a component's:

- **Look:** `.Icon` and `.Color`, which the Assets panel, the picker, the asset fields and the Inspector's header ask for (`IconOf` and `ColorOf`, a plain file for what isn't registered).
- **Create:** `.Create(name, extension, make)` makes the type appear in the Assets panel's create menus, which loop over the registry, and in the name dialog.
- **Open:** `.Open(fn)` is what a double-click and **Open** in the right-click menu do. A type without it, like a material, is only edited in the Inspector.
- **Thumbnail:** `.Thumbnail(fn)` gives the picture the Assets panel, the picker, the asset fields and the texture's preview show instead of the icon.
- **Viewport drop:** `.ViewportDrop(fn)` is what dropping the asset on the Scene view does, like a scene making an instance. What a drop does through the components' fields (spawning an entity, setting a field) stays generic.
- **Sections:** `.Section<S>()` adds a section to the type's Inspector, and `.Constrain(fn)` keeps its document consistent after an edit, like a material dropping the properties its shader lacks.

The Inspector draws an asset through an `AssetView`, which the registry makes for the asset (`MakeView`) and is bound to it: the Inspector makes another when the selection moves, calling `Leave` on the old one first. The view is a list of sections, each an `AssetSection<T>` that keeps its own UI state, such as a texture's size read once, and draws in the style of the component inspector: a foldable `ui::Section` with `props` rows. A list goes inside a section with the rows it belongs with, like a mesh's material slots and companions under its Details, so it is never a section of its own whose header repeats the list's. The built-in ones come from the kind's `AssetTraits<T>`, never from the registration:

- **Data kinds** (`Stored == DocumentFile::Asset`, a material) draw their fields in place, under the kind's name, with no buttons. A kind whose document can't be copied and compared (`EditableDocument`, which `AssetEdits::Set` needs too, and a scene is not) has none: it is edited where it is open.
- **Imported kinds** (`Stored == DocumentFile::Meta`) end with **Import Settings**, the fields of their document with **Apply** and **Revert**, which are enabled while it is unsaved.
- **Read-only assets** (`AssetInfo::ReadOnly`) draw every section disabled, except one that only shows what the asset has, like a mesh's Details with its companions. Their asset fields are greyed, but clicking one still shows what it holds in the Assets panel, as a companion does: `AssetField` is read-only in a disabled scope, and `ReadOnlyAssetField` draws one that never can be changed.

A section edits a copy of the document, which the view hands back to `AssetEdits` whole. After an edit the view loads what the document refers to (through its fields' `ForEachReference`), then runs the constrain. While the asset picker is open the constrain waits, so Escape can put back the old choice with everything it had, and it runs once the picker is closed, or when the view is left. A view of one asset has its own id scope, so views of several assets can be drawn side by side.

### Undo

`EditHistory` holds the steps, the limit of 100 and `Commit`, `Undo` and `Redo`, and knows nothing about what is edited. The editable parts are its sources (`EditSource`), added in the order they are collected from. On `Commit` each hands over what changed since the last one as changes (`EditChange`), and if any did, they are one step. Undo applies a step's changes in reverse and redo forward, so the scene's and the assets' edits are undone in the order they were made. A source and what its changes refer to have to outlive the history.

- **Scene:** `SceneEdits` works like Unity's `Undo.RecordObject`: code that changes the scene records what it is about to change (`Record`), creates (`RecordCreated`) or destroys (`RecordDestroy`), through `ProjectSession::GetSceneEdits()`, and the commit keeps each recorded entity that did change as it was before and after. Undo puts back only those, so the rest of the scene, its entity handles and the Hierarchy's open nodes stay as they are. A deleted entity comes back with what was under it, its ids and its place among its siblings. A step keeps whole states rather than what was done, so an edit nobody recorded only means that one can't be undone.
- **Assets:** `AssetEdits` keeps one list of the changes of the step being recorded, an `AssetChange<T>` for each asset that was set, so a kind that can be edited needs only its Inspector to call `Get` and `Set`. A change holds the asset's document from before and after, not the asset, so editing a texture's settings doesn't copy its pixels, and `Set` of an equal document, or back to where the step started, is no change. `Set` records the asset's state from before the step by itself, so panels never record assets. Import settings are such an edit too. Undo and redo write a document back through `AssetManager::Edit`, like any edit, and a change for an asset that has gone is skipped.

- **Capturing and setting:** a step keeps an entity as a snapshot (`SceneEntities` made by `CopyEntity`), and puts it back with `CopyEntity` or `OverwriteEntity`, the way an instance copies, so a snapshot holds runtime and unknown components too. A recorded entity is kept only if it changed (`SameEntity`), and what is worked out from the components never counts. An undone material drop leaves the slot empty again.
- **Who records:** the Hierarchy and the Scene view record their edits through `ProjectSession::GetSceneEdits()`. The Inspector and the gizmo change the selected entity directly, and Scene Settings the scene's settings, so the session records those whenever nothing is being edited.
- **When a step ends:** on the frame after an ImGui item stops being active, the gizmo stops being dragged (`EditorContext::GizmoInUse`) or the asset picker closes, so what a field takes from the picker belongs to the step. Also after deferred actions ran, or after a panel calls `ProjectSession::MarkEdited` for an edit done at once. The session asks the mode whether anything is being edited, so it needn't know what. The Inspector marks it too, so a drop onto a field ends its step right away. A timer ends any other, a few times a second. A whole drag, typing a name or a visit to the picker is one step, and undo first ends the step being recorded.
- **The selection:** an entity that undo brings back is a new one, so it is selected again by its id if it was selected before the edit.
- **What resets it:** opening a scene, which also drops the asset steps. Unsaved asset edits stay, but can't be undone from the other scene.
- **The saved state:** unsaved is a mark that an edit sets (`AssetManager::Edit`), so nothing is compared or copied each frame. Every step has an id, and `EditHistory::Position()` is the id of the last one done. Saving an asset notes the position, and when undo or redo comes back to it, `MarkSaved` clears the mark. A position is never reused, so a redo branch that was cut off never matches. An edit nobody recorded isn't a step and doesn't mark the scene, so what a panel changes is recorded before it is, and `MarkEdited` ends the step.
- **The shortcuts:** `Ctrl+Z`, and `Ctrl+Y` or `Ctrl+Shift+Z`, except in a text field, which has its own undo. The 100 latest steps are kept.
- **Not covered:** anything done to asset files, like deleting, renaming or importing them.

### Recovering unsaved scenes

A copy of the open scene's unsaved changes is kept, to offer back after the editor didn't close normally. `RecoveryFiles` keeps named copies in `.crimson/recovery/`, knowing only names and bytes. It writes them on one background thread through `WriteFileSafely` (a temp file, then a rename), and from the main thread everything behaves as if the writes were synchronous: asking about a file waits for its write.

- **Writing:** every 30 seconds, `ProjectSession` writes the open scene on the main thread, as that reads the registry and the asset manager, if it is unsaved and the history has moved since the last copy, so only the disk write is on the other thread. A copy is named `<scene id>.scene`.
- **Offering:** every scene load checks for a copy. One that isn't newer than the scene's file is deleted without asking. A newer one opens a **Recover Scene** dialog with when it was written. **Restore** loads it as unsaved changes: the file is untouched until the scene is saved. **Discard** deletes the copy.
- **Removing:** on a successful save, on a normal close of the project, quitting or switching scenes (including **Discard** in the unsaved changes dialog), when the scene's changes are undone back to its file, and when the scene's file is deleted. Only a copy this session wrote or restored is removed, so one that was offered and not answered stays for next time.
- **Not covered:** unsaved asset edits (#146).

### Look and layout

- **Theme:** the editor's colors and sizes are named once in `crimson_editor/ui/editor_theme.hpp` as design tokens (surfaces, one accent, status colors, a spacing scale, one radius, a type scale and a muted color for each kind of asset), and panels use those names rather than writing values out. The size follows the monitor's scaling when the editor starts. [ui.md](ui.md) has the tokens and the rules for them.
- **Fonts and icons:** Inter Regular and Bold are used for text, at 14 px, with the [Lucide](https://lucide.dev) icon font merged into both, so a label can hold an icon from `crimson_editor/ui/icons.hpp`. Inter is loaded without its private use area, which is where Lucide's icons are. The fonts live in `editor/ui/resources/` and are bundled like the engine's resources, but never go through the asset manager. Their licenses are in [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md).
- **Inspector rows:** they come from `crimson_editor/ui/property_fields.hpp`.
  - The label sits in a column on the left.
  - Vector fields have a stripe for each axis.
  - Right-clicking a field or its label offers **Reset to default**: a component's own default, a material property's `@default` from its shader, or no texture.

### Per-user files

Kept in `%APPDATA%/Crimson` on Windows, and `~/.config/crimson` elsewhere:

- `imgui.ini`: the layout
- `recent_projects.json`: the projects the project manager lists, and the scene each was last on
- `settings.json`: the preferences, such as the External Script Editor

What can be made again is kept in the cache folder instead, which holds nothing else: `%LOCALAPPDATA%/Crimson/Cache` on Windows, and `~/.cache/crimson` elsewhere (`$XDG_CACHE_HOME/crimson` if it is set). What importing the engine's own assets makes goes in it, with a folder per kind of import:

- `shaders/`: the compiled built-in shaders. `CRIMSON_CACHE` names another folder to use instead, as the GPU tests and CI do to share one.
