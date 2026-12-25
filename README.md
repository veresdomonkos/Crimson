# Crimson Engine

Crimson is a small real-time 3D engine in C++23, with an editor. It renders with **Vulkan 1.3** or **OpenGL 4.5** from the same HLSL shaders. **Crimson Editor** is where scenes are put together, materials and shaders are made, and assets are kept.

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

- **Physically based rendering** in linear HDR, with directional, point and spot lights that can all cast shadows.
- **HLSL shaders that reload as you save**, with the material's properties read from the shader itself.
- **Scenes inside scenes**: any scene can be placed in another one, so there is no separate prefab type.
- **Play mode**: run a copy of the open scene in the editor, pause it, step it, and be back where you were.
- **Rigid body physics** by Jolt, with materials and collision layers.
- **Input actions** for keyboard, mouse and gamepad, set up in the project.
- **glTF and OBJ models**, imported with their materials.
- **Undo** for every change to the scene, its materials and the project's settings, and copies of unsaved scenes after a crash.

Code of a project's own can't be loaded into the editor yet. That is the biggest piece missing for the [first release](#roadmap), and [Game code](docs/guide/game-code.md) says what is there today.

## Download

Builds of each release go on the [Releases page](https://github.com/veresdomonkos/Crimson/releases), with the demo project. The first one, v0.1, isn't out yet. Until then, build it from source.

- **Windows** needs 10 or newer and a graphics driver. The driver brings `vulkan-1.dll`, which the editor needs to start even with `--opengl`.
- **Linux** is one AppImage, for Ubuntu 24.04 or newer, on X11 or on Wayland through XWayland.
  - Make it executable with `chmod +x`.
  - If it complains about FUSE, install `libfuse2t64` (`libfuse2` on older distros).
  - It needs a graphics driver with the Vulkan loader (`libvulkan1`).

## Building from source

```bash
git clone --recursive https://github.com/veresdomonkos/Crimson.git
cd Crimson
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target crimson_editor
```

It needs a C++23 compiler, CMake 3.22+, the [Vulkan SDK](https://vulkan.lunarg.com/) and Git LFS. [Building, testing and releasing](docs/development.md) has the details, such as which MinGW to use on Windows.

Then start the editor and open `samples/Demo`. [First steps](docs/guide/first-steps.md) goes on from there.

## Documentation

- [The guide](docs/README.md#the-guide), for making something with Crimson: the editor, assets, physics, input and shaders
- [The architecture](docs/README.md#the-architecture), for changing the engine or the editor
- [Contributing](CONTRIBUTING.md): how work goes from an issue to a merged pull request

## Roadmap

The work is planned in [milestones](https://github.com/veresdomonkos/Crimson/milestones):

- **v0.1, First game:** import models, build a scene, write gameplay code, play it, and ship it as a standalone player
- **v0.2, Gameplay systems:** physics, audio, animation and game UI
- **v0.3, Authoring:** instances that can differ from their source, and a more comfortable editor
- **v0.4, Rendering quality:** lighting and shadows that hold up on a large level
- **v0.5, Speed and polish**

## License

Crimson is under the [MIT License](LICENSE). The fonts and libraries it ships with have their own, in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
