# Crimson Engine

A small real-time 3D engine in C++23 with its own editor, rendering with **Vulkan 1.3** or **OpenGL 4.5** from the same HLSL shaders.

<p align="center">
  <img src="docs/images/editor-overview.png" alt="Crimson Editor with the demo scene, the bunny selected" width="900">
</p>

## Materials and shaders

Lighting is physically based, in linear HDR. Shaders are HLSL and reload as you save, and a material shows the properties its shader declares. [Writing shaders](docs/guide/shaders.md)

<p align="center">
  <img src="docs/images/editor-material.png" alt="The demo scene with the material of the bunny in the Inspector" width="900">
</p>

## Play mode

**Play** runs a copy of the open scene in the editor. Pause it, step it, and **Stop** to be back where you were. [The editor](docs/guide/editor.md#play)

<p align="center">
  <img src="docs/images/editor-play.png" alt="The demo scene running in the Game panel, with frame statistics" width="900">
</p>

## Assets

glTF and OBJ models are imported with their materials, and a file that changes is imported again. The Inspector shows what an import made and how to change it. [Models, textures and materials](docs/guide/assets.md)

<p align="center">
  <img src="docs/images/editor-assets.png" alt="A model selected in the Assets panel, with its import settings in the Inspector" width="900">
</p>

## Also in

- Directional, point and spot lights, which can all cast shadows
- Scenes inside scenes, so there is no separate prefab type
- Rigid body physics by Jolt, with physics materials and collision layers
- Input actions for keyboard, mouse and gamepad
- Undo for changes to the scene, materials and project settings, and copies of unsaved scenes after a crash

A project's own code can't be loaded into the editor yet, the biggest piece missing for the [first release](#roadmap). [Game code](docs/guide/game-code.md) says what is there today.

## Download

Builds of each release go on the [Releases page](https://github.com/veresdomonkos/Crimson/releases), with the demo project. The first one, v0.1, isn't out yet. Until then, build it from source.

- **Windows** needs 10 or newer and a graphics driver. The driver brings `vulkan-1.dll`, which the editor needs to start even with `--opengl`.
- **Linux** is one AppImage, for Ubuntu 24.04 or newer, on X11 or on Wayland through XWayland.
  - Make it executable with `chmod +x`.
  - If it complains about FUSE, install `libfuse2t64` (`libfuse2` on older distros).
  - It needs a graphics driver with the Vulkan loader (`libvulkan1`).

## Building from source

With a C++23 compiler, CMake 3.22+, the [Vulkan SDK](https://vulkan.lunarg.com/) and Git LFS:

```bash
git clone --recursive https://github.com/veresdomonkos/Crimson.git
cd Crimson
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target crimson_editor
```

Start the editor and open `samples/Demo`, then follow [First steps](docs/guide/first-steps.md). [Building, testing and releasing](docs/development.md) has the details, such as which MinGW to use on Windows.

## Documentation

- [The guide](docs/README.md#the-guide): making something with Crimson
- [The architecture](docs/README.md#the-architecture): changing the engine or the editor
- [Contributing](CONTRIBUTING.md): from an issue to a merged pull request

## Roadmap

The work is planned in [milestones](https://github.com/veresdomonkos/Crimson/milestones):

- **v0.1, First game:** import models, build a scene, write gameplay code, play it, and ship it as a standalone player
- **v0.2, Gameplay systems:** physics, audio, animation and game UI
- **v0.3, Authoring:** instances that can differ from their source, and a more comfortable editor
- **v0.4, Rendering quality:** lighting and shadows that hold up on a large level
- **v0.5, Speed and polish**

## License

Crimson is under the [MIT License](LICENSE). The fonts and libraries it ships with have their own, in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
