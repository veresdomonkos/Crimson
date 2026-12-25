# Crimson Engine

Crimson is a small real-time 3D engine in C++23, with an editor. It renders with **Vulkan 1.3** or **OpenGL 4.5** from the same HLSL shaders, in linear HDR with physically based materials, lights and shadows. **Crimson Editor** is where scenes are put together, materials and shaders are made, and assets are kept, in a dockable layout built on Dear ImGui.

<p align="center">
  <img src="docs/images/editor-overview.png" alt="Crimson Editor with the demo scene, the bunny selected" width="900">
</p>

<table>
  <tr>
    <td align="center" valign="top"><img src="docs/images/editor-material.png" alt="A material in the Inspector" height="300"><br>Materials show what their shader declares</td>
    <td align="center" valign="top"><img src="docs/images/editor-assets.png" alt="The Assets panel" height="300"><br>The project's assets</td>
    <td align="center" valign="top"><img src="docs/images/project-manager.png" alt="The project manager" height="300"><br>Projects</td>
  </tr>
</table>

## Highlights

- **Physically based rendering:** metallic-roughness materials with the same slots as glTF, rendered in linear HDR and tone mapped for the screen.
- **Lights and shadows:** any number of directional, point and spot lights, each of which can cast a shadow.
- **Scene cameras:** perspective or orthographic cameras that look along their -Z axis, one of them the scene's main camera, which the Scene view can look through.
- **Built-in shaders:** lit with glTF or mask-map packing, with parallax or triplanar and biplanar projection, unlit, and debug views of normals and UVs.
- **Shaders that reload as you save:** HLSL, compiled inside the editor for both backends, with the material's properties and textures read from the shader itself.
- **Scenes inside scenes:** any scene can be placed in another one as an instance. That's how reusable pieces are made, without a separate prefab type. Drag an entity from the Hierarchy to the Assets panel to make a scene of it, which takes its place, and **Unpack** an instance to make its entities ordinary ones again.
- **Play mode:** **Play**, **Pause**, a single step and **Stop** in the menu bar run a copy of the open scene, shown in a **Game** panel through the main camera. What is changed in it is gone after Stop, and the scene is as before. Physics runs in it, while code of your own comes with scripting.
- **Physics:** rigid bodies and box, sphere, capsule and mesh colliders, simulated by Jolt. Physics materials set how things slide and bounce, and collision layers which of them collide.
- **Input actions:** what a player can do is named once in the project, like Jump or Look, with keys, the mouse and gamepad buttons for it. Keys are shown as the keyboard layout in use has them, and gamepads can be connected at any time.
- **glTF models:** a `.gltf` or `.glb` imports as a scene of its nodes, with its meshes, materials and the textures it holds, and is dropped into another scene as an instance.
- **Built-in meshes:** a cube, sphere, cylinder, capsule, plane and quad, from **Create 3D Object**.
- **An editor that stays out of the way:**
  - Unity-style camera controls and gizmos
  - Hierarchy search
  - duplicate, copy and paste entities (also into another scene or editor window) and the values of a component, and drag entities between rows to reorder them
  - undo and redo for every change to the scene, its materials and the project settings
  - an Inspector where every field resets to its default
  - errors and saves shown in the corner, so nothing goes unnoticed
- **Your own tools:** shaders open in VS Code, Visual Studio, Rider or CLion, and other files in their usual program, or in Explorer.
- **Two backends, one engine:** Vulkan and OpenGL behind the same interfaces, both tested on every change.

## Download

Builds of each release are on the [Releases page](https://github.com/veresdomonkos/Crimson/releases), with the demo project.

- **Windows** needs 10 or newer and a graphics driver, as `vulkan-1.dll` comes with the driver. It needs that file to start even with `--opengl`.
- **Linux** is one AppImage, built on Ubuntu 24.04 so it runs on that or newer.
  - Make it executable with `chmod +x`.
  - If it complains about FUSE, install `libfuse2t64` (`libfuse2` on older distros).
  - It needs a graphics driver with the Vulkan loader (`libvulkan1`).
  - It runs on X11, or on Wayland through XWayland.

## Building from source

```bash
git clone --recursive https://github.com/veresdomonkos/Crimson.git
cd Crimson
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target crimson_editor
```

It needs a C++23 compiler, CMake 3.22+, the [Vulkan SDK](https://vulkan.lunarg.com/) and Git LFS. [docs/development.md](docs/development.md) has the details, including which MinGW to use on Windows, the options, and running the tests.

## First steps

1. **Open a project.** Start the editor and open `samples/Demo`, or make a new project, which is a folder with an `assets/` folder in it. `--project <folder>` opens one straight away. The editor uses Vulkan, and OpenGL if Vulkan can't start; `--opengl` picks OpenGL.
2. **Add something to the scene.** Right-click in the Hierarchy, or use the **Create** menu, for an empty entity, a light, or a built-in mesh under **Create 3D Object**. Meshes can also be dragged from the Assets panel into the Scene view. An `.obj` with an `.mtl` has a material for each of its materials, which show under the mesh in the Assets panel as soon as it is in the project (the arrow on its tile, which lists the mesh first) and are used when the mesh is dropped into the scene. **Extract** in a material's menu copies it to a file of its own to change, which the mesh uses by default from then on, and the imported one stays under the mesh. A `.gltf` or `.glb` model works the same: its meshes and textures show under it too, only its materials can be extracted, and dropping it in the Scene view makes an instance of its scene, which has no **Open**, as it is made again from the model's file.
3. **Give it a material.** Right-click in the Assets panel for **New Material** (all the **New** items come from one menu), pick it with the picker next to the Mesh Renderer's material, or drop it on the mesh in the Scene view.
4. **Write a shader.** **New Shader** in the Assets panel starts a lit one. Double-click it to open it in the code editor set in **Edit > Preferences**, and it reloads every time it's saved. [docs/shaders.md](docs/shaders.md) has what a shader can use.
5. **Save.** **File > Save All** or `Ctrl+S` saves the scene and every asset you edited. Import settings are applied with **Apply**, which imports the asset again and can be undone like any edit, so they are never unsaved. Closing with unsaved changes asks first. If the editor closes without saving, opening the scene again offers its unsaved changes. If the scene's file changes on disk while it has unsaved edits, the editor asks whether to reload it or keep your edits.

| Panel | What it's for |
|:------|:--------------|
| **Scene** | the scene, with a gizmo on the selection. The camera button in its toolbar looks through the selected camera. |
| **Game** | the scene through its main camera, also without **Play**, in the shape of the space it has or a fixed ratio. While the game runs, a click into the picture gives it the keyboard and mouse. |
| **Hierarchy** | the scene's entities, all under one at the top, which is named after the scene's file until you give it another name. Drag onto a row to reparent, or between rows to reorder (the order is saved). `F2` or double-click renames, `Delete` deletes, and search is at the top. Right-click for **Copy**, **Paste**, **Paste as Child** and **Duplicate**, and on an instance for **Unpack**. Drag an entity to the Assets panel to make a scene of it. |
| **Inspector** | the selected entity or asset. Right-click any field to reset it, and a component's title for **Copy Values** and **Paste Values**, or **Paste as New Component** on an entity that doesn't have it. Pick assets and entities with the button next to a field, or drop them on it (entities from the Hierarchy, and only those with the component that the field asks for), and click the name to see where it is. Lists fold, and a mesh's Import Settings say which material each of its parts uses. |
| **Assets** | the project's files. Drag them into the scene or the Inspector, drop an entity from the Hierarchy to save it as a scene, and right-click for more: **Open** (scenes too), **New** for each kind that can be made, and **Extract** for what an import made, which copies it to a file that the model uses by default from then on while the imported one stays. **Show Engine Content** adds the engine's built-in ones under an Engine root of their own, named with a prefix for their kind: `S_Lit.hlsl`, `M_Default.mat`, `SM_Cube.obj`. |
| **Console** | everything the engine logs |
| **Scene Settings** | ambient light, the main camera and post-processing (exposure and tone mapping), saved with the scene |
| **Project Settings** | settings saved with the project and shared by everyone on it, the main scene, which a built game starts with, the input actions: what the player can do, and the keys and gamepad buttons for it, and gravity and the collision layers. They are saved at once, and can be undone. Opened from **Edit > Project Settings**. |
| **Stats** | frame times, draw calls and triangles |

Every panel but Scene can be closed from its tab and opened again from **View**, which also has **Reset Layout**.

## Editor controls

Based on Unity's scene view. Mouse controls start over the Scene panel, and the move keys fly the camera while the right mouse button is held.

| Input | Action |
|:------|:-------|
| Right mouse (hold) + `W` `A` `S` `D` or arrow keys | Move where the camera looks |
| Right mouse (hold) + `Q` / `E` | Down / up |
| `Shift` | Move 3 times faster |
| Right mouse (hold) | Look around |
| Scroll while holding the right mouse button | Change the move speed |
| Middle mouse (hold) | Pan |
| Scroll | Zoom |
| `Alt` + left mouse (hold) | Orbit |
| `Alt` + right mouse (hold) | Zoom |
| `F` | Frame the selected entity |
| Left click | Select the nearest mesh under the mouse by its bounds, or clear the selection. The selection gets an outline. |
| `W` / `E` / `R` | Gizmo: move / rotate / scale, while the Scene panel has focus |
| `Delete` | Delete the selected entity, while the Scene or the Hierarchy panel has focus |
| `Left Ctrl` while dragging the gizmo | Snap to 0.5 units, 15 degrees or 0.1 scale |
| `F2` | Rename the selected entity, in the Hierarchy |
| `Shift` + `Esc` | Take the input back from the running game |
| `Ctrl+D` | Duplicate the selected entity, right after it, while the Scene or the Hierarchy panel has focus |
| `Ctrl+C` / `Ctrl+V` | Copy the selected entity, and paste it after the selected one (or last under the scene's top entity, with that or nothing selected). It stays where it was in the world. |
| `Ctrl+Shift+V` | Paste as the last child of the selected entity |
| `Ctrl+S` | Save everything |
| `Ctrl+Z` | Undo the last change to the scene or a material |
| `Ctrl+Y` or `Ctrl+Shift+Z` | Redo |

## Roadmap

The work is planned in [milestones](https://github.com/veresdomonkos/Crimson/milestones):

- **v0.1, First game:** the first release, an engine you can make a game with: import real models, build a scene, write gameplay code, play it in the editor and ship it as a standalone player.
- **v0.2, Gameplay systems:** physics, audio, animation and game UI, the systems a game needs beyond moving things around.
- **v0.3, Authoring:** building content is comfortable: scene editing, instances that can differ from their source, and an asset workflow that reloads, previews and knows what uses what.
- **v0.4, Rendering quality:** lighting and shadows hold up on a large level such as Sponza.
- **v0.5, Speed and polish:** the editor stays responsive while loading and compiling, and looks and feels like a finished tool.

Each milestone is split into epics, issues labeled `type: epic` whose parts are their sub-issues. Issues that have to come first are marked as blocking the ones that need them.

## Contributing

[CONTRIBUTING.md](CONTRIBUTING.md) is how work goes, from an issue to a merged pull request. How it all works is in the docs:

- [architecture](docs/architecture.md): the engine and the editor
- [shaders](docs/shaders.md): writing shaders
- [development](docs/development.md): building, testing, releasing and profiling
- [deliver](docs/deliver.md): taking an issue to a pull request with Claude Code's `/crimson-deliver`

## License

Crimson is under the [MIT License](LICENSE). The fonts it ships with have their own licenses, in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
