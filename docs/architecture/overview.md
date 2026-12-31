# Architecture overview

For someone who is about to change the engine or the editor: the parts, what may depend on what, and where to look. Each part has a page of its own, listed in [the documentation's index](../README.md#the-architecture).

```mermaid
flowchart TD
    Main[main] --> Desk[backends::SDLDesktop]
    Main --> App[EditorApplication]
    App -->|Desktop| Desk
    Desk --> GB[GraphicsBackend]
    App --> Win[Window and Surface]
    Desk -->|opens| Win
    GB --> Dev[GraphicsDevice]
    GB --> Res[GpuResourceManager]
    GB --> Ren[Renderer]
    App --> UI[ui::Host]
    UI --> Win
    UI --> Res
    App --> Mode[ProjectSessionMode]
    Mode --> Session[ProjectSession] --> AM[AssetManager]
    Session --> Play[PlayMode] --> Game
    Mode --> GA[GpuAssets]
    GA --> AM
    GA --> Res
    Mode --> SR[SceneRenderer] --> GA
    Ren --> Dev
    Ren --> Res
```

## Where things are

| Folder | What is in it |
|:-------|:--------------|
| `engine/` | the engine, one folder for each library |
| `editor/` | Crimson Editor: `ui/` (the UI layer), `core/` (the application, its modes and panels) and `main.cpp` |
| `tests/` | one folder for each library (no GPU), `gpu/` (the real backends) and `support/` (fakes and helpers) |
| `samples/Demo/` | a project with test meshes and materials |
| `tools/` | scripts that make the built-in meshes and check the conventions |
| `cmake/` | embedding files into the executable, linking statically, precompiled headers |
| `external/` | third-party code, most of it as submodules |

## Libraries

Each library is a folder with its own `CMakeLists.txt`, its public headers in `include/crimson/<library>/` and its sources in `src/`. CMake links it to only what it may depend on, so a header that points the wrong way isn't found and the build fails.

| Library | What it holds | Depends on |
|:--------|:--------------|:-----------|
| core | the log, events, input, the `Window` interface, files, hashing | |
| renderer | the interfaces to the GPU and the desktop, frames, the shader compiler, the engine's shaders | core |
| backends | `backends::SDLDesktop`, and behind it SDL, Vulkan and OpenGL | renderer |
| reflection | `TypeInfo`, the registry, the kinds of value, checked pointers | core |
| assets | asset ids, the database, JSON, importing, loading, GPU copies | reflection, renderer |
| scene | scenes, entities, projects, the glTF importer, `SceneRenderer` | assets |
| game | what runs a scene: `Game`, scopes, behaviours, queries, events | scene |
| physics | the `Physics` interface, the physics components and materials | game |
| physics jolt | `JoltPhysics`, which simulates them | physics |
| bootstrap | the engine put together: the list of all its types, and `MakeGame` | physics jolt |
| engine resources | the one embedded table of the engine's shaders, materials, meshes and scenes | |
| editor ui | the theme, the widgets, the panel framework, the ImGui glue | core, renderer |
| editor core | the application, its modes, the panels, the project session | bootstrap, physics jolt, editor ui |

- **A lower library names nothing of a higher one,** not even in a forward declaration. When a higher one has more to say about something, it derives it from a base of the lower one, as with [roles](types.md#roles).
- **A type is declared and registered in the library whose code gives it meaning:** a collider in physics, a light in scene. Each such library has a function that lists its types (`RegisterPhysicsTypes`), and `RegisterEngineTypes` calls them all.
- **Only programs that open a window link the backends:** the editor's `main.cpp`, the GPU tests and the pictures of the editor. They pass the renderer's `Desktop&` on, so the editor core sees no SDL, Vulkan or OpenGL. `crimson_tests` links them only for the tests in `tests/backends/`.
- **Third-party code is linked privately** where one library uses it. Including Jolt outside of `physics_jolt`, or ImGui outside of the editor's UI layer, fails to build. A game without physics leaves Jolt out by not linking bootstrap: it lists its types and makes its `Game` itself.
- **With and without the editor:** `CRIMSON_BUILD_EDITOR=OFF` builds the engine alone, as a game has it. What only the editor needs of a type (labels, ranges, icons, presets) is declared next to the type, inside `#ifdef CRIMSON_EDITOR` in the headers. The definition changes the layout of `TypeInfo`, so it is one setting for the whole build.
- **`src/` mirrors the headers.** A `src/` subfolder without a header folder is for one backend or one OS: `sdl`, `opengl`, `vulkan`, `os/windows`, `os/posix`. A test may include the private headers of its own library only.
- **`resources/` holds the files a library reads.** `crimson::engine_resources` embeds them into one table, and the programs pass it down as a `std::span<const EmbeddedFile>`, so no library reads a global list.

## Rules that run through all of it

- **What is const can only be read, and changing something is a call of its own** (`Patch`, `Emplace`). That is how changes are noticed, without anyone comparing. It holds for [entities](scenes.md#reading-and-writing), [assets](assets.md#changing-an-asset) and [values of any type](types.md#pointers-that-know-their-type).
- **The engine knows nothing of undo or of what is unsaved.** The editor has [classes of its own](undo.md) that make a change and record it.
- **The GPU copies of assets change in one place in the frame** (`GpuAssets::Sync`), and nothing waits for the GPU to destroy something. See [Assets](assets.md#gpu-copies) and [Rendering](rendering.md#gpu-resources).
