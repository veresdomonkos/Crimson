# Building, testing and releasing

For someone who builds Crimson from source: what it needs, its options, the tests, CI, releases and profiling.

## Requirements

- A C++23 compiler: GCC 13+, Clang 16+ or MSVC 19.35+
- CMake 3.22+
- The [Vulkan SDK](https://vulkan.lunarg.com/) 1.3+, for the headers, the loader and the validation layers
- A GPU and driver with Vulkan 1.3 (dynamic rendering, synchronization2) and/or OpenGL 4.5
- [Git LFS](https://git-lfs.com/), for the fonts, the icons, the meshes and the sample project
- On Linux, the headers of X11 and udev, which SDL needs for windows and gamepads, and those of GTK for the file dialogs. On Ubuntu they are `apt install libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxfixes-dev libudev-dev libgtk-3-dev`. Without udev's, SDL builds without a word but may not notice a gamepad.
- Optionally [ccache](https://ccache.dev/) 4.8+, which makes rebuilding files that were built before almost free. CMake uses it when it is on the PATH. It is `pacman -S mingw-w64-ucrt-x86_64-ccache` in MSYS2 and `apt install ccache` on Ubuntu.
- Optionally [lld](https://lld.llvm.org/), which links the large Debug builds many times faster than GNU ld. CMake uses it when the compiler can. It is `pacman -S mingw-w64-ucrt-x86_64-lld` in MSYS2 and `apt install lld` on Ubuntu.

### Windows

The editor is developed with MinGW. **Use the one from [MSYS2](https://www.msys2.org/)'s UCRT64 environment** (`pacman -S mingw-w64-ucrt-x86_64-gcc`).

The MinGW that CLion 2026.2 bundles can't link the editor. Its static `libwinpthread` is built for UCRT while the rest of it uses MSVCRT, so linking fails with an undefined reference to `__intrinsic_setjmpex`. In CLion, add a MinGW toolchain at the `ucrt64` folder of MSYS2, keep the bundled CMake and Ninja, and use it for the CMake profiles.

## Building

```bash
git clone --recursive https://github.com/veresdomonkos/Crimson.git
cd Crimson
git lfs pull
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target crimson_editor
```

- **Debug info:** the libraries in `external/` only get line tables, so call stacks through them still have files and lines, but their variables can't be inspected. Our own code gets full debug info.
- **Static linking:** the editor needs no DLLs but the system's and the graphics driver's, so the executable can run from anywhere.
- **Precompiled headers:** `cmake/PrecompileHeaders.cmake` lists standard and third-party headers only, because an edit to a header in the list rebuilds the whole target. Files keep their own includes, and the `linux-gcc` CI job builds without precompiled headers, so a missing one fails the pull request. The backends' list has the Vulkan headers too. That was measured at about 5% more compile time than a separate list for the Vulkan files, which isn't worth a second target.
- **SPIRV-Tools:** glslang uses it to legalize the SPIR-V it makes from HLSL, so `external/SPIRV-Tools` and `external/SPIRV-Headers` are submodules of their own. When glslang is updated, move both to the commits in its `known_good.json`, and raise the version of the `ShaderImporter` ([why](architecture/importing.md#the-import-cache)).
- **Platform code:** what differs between Windows and Linux goes in files for each platform, which CMake picks, not in `#ifdef` blocks in shared code: `src/os/windows/` and `src/os/posix/` in core, `src/platform/windows/` and `src/platform/posix/` in the editor. Core's compile definitions give every target that links it `NOMINMAX` and `WIN32_LEAN_AND_MEAN` on Windows, so `windows.h` is included plainly.
- **Measuring performance:** use **Release** (or RelWithDebInfo). Debug builds, especially with validation layers enabled, are many times slower and give misleading numbers.
- **Choosing a backend:** Vulkan is the default, and the editor falls back to OpenGL, with an error in the log, when Vulkan can't start. When it starts and then can't draw to the window, the editor says so and stops. `--opengl` (or `--vulkan`) on the command line picks the backend, and `--project <folder>` opens a project straight away.

| Setting | Does |
|:--------|:-----|
| `-DCRIMSON_BUILD_TESTS=OFF` | leaves the tests out |
| `-DCRIMSON_BUILD_EDITOR=OFF` | leaves out the editor and the tests, which need it, and what the engine's types have only for the editor (see [Libraries](architecture/overview.md#libraries)). `--target crimson_physics` builds the whole engine but for the backends. |
| `-DCRIMSON_ENABLE_PROFILER=OFF` | compiles the Tracy instrumentation out |
| `-DCRIMSON_USE_CCACHE=OFF` | builds without ccache, even when it is installed |
| `-DCRIMSON_USE_LLD=OFF` | links with the compiler's default linker, even when lld is installed |
| `-DCMAKE_DISABLE_PRECOMPILE_HEADERS=ON` | builds without precompiled headers, to check that every file includes what it uses |
| `CRIMSON_VSYNC=1` | limits the editor to the display's refresh rate. It renders as fast as it can otherwise. |
| `CRIMSON_VK_SYNC_VALIDATION=1` | adds synchronization validation to the Vulkan validation layers, which Debug builds turn on when they are installed |

## Git hooks

Configuring CMake sets `core.hooksPath` to [`.githooks`](../.githooks), unless the checkout already has hooks of its own set. Without CMake, `git config core.hooksPath .githooks` does the same. The hooks refuse a commit that breaks the [conventions](../CONTRIBUTING.md):

- **pre-commit:** a commit on `main`, a branch without one of the [prefixes](../CONTRIBUTING.md#branches), and staged lines with trailing whitespace, a CR or tab indentation (in C++, HLSL and CMake files, set in [`.gitattributes`](../.gitattributes)). It also refuses a changed source or text file that doesn't end with a newline. Only the lines and files a commit changes are checked, so older code is left alone until it is edited.
- **commit-msg:** an empty subject, one that ends with a period or is over 100 characters, and a body without a blank line before it.

The rules are in [`tools/check_conventions.sh`](../tools/check_conventions.sh), which the `conventions` CI job runs too, so `--no-verify` only moves the failure to the pull request. It can also run by hand:

```bash
sh tools/check_conventions.sh branch "$(git branch --show-current)"
sh tools/check_conventions.sh files --cached
sh tools/check_conventions.sh files main...HEAD
```

## Testing

```bash
cmake --build build --target crimson_tests crimson_gpu_tests crimson_editor_pictures
ctest --test-dir build --output-on-failure
```

Tests use [Catch2](https://github.com/catchorg/Catch2). **A run fails on any logged error that a test didn't expect**, and in Debug builds that includes validation errors.

### `crimson_tests`

This needs no GPU or window. Its folders mirror the libraries (`tests/core`, `renderer`, `backends`, `types`, `assets`, `scene`, `runtime`, `physics`, `editor_ui` and `editor`), and a test may include its own library's private headers. It covers everything above the graphics APIs.

What tests are written with is in `tests/support/`:

| For | Use |
|:----|:----|
| code that makes GPU resources or records frames | `fake_gpu.hpp`, which stands in for `GpuResourceManager` and `Renderer` |
| code that needs a window | `fake_window.hpp`. `Input` needs none, as it is fed events. |
| a running game with physics | `physics_game.hpp`, a real `Game` with code of the test in its stages |
| assets and projects | `temp_folder.hpp`, with real files in it |
| glTF models | `gltf_files.hpp`, which makes them in memory, so no model is kept in the repository |
| types made at runtime | `script_types.hpp`, which makes them the way a script engine would |

- **Testability costs nothing per frame:** nothing gains a virtual function just to be faked. `BuildDrawOrder` takes its materials as a template parameter, and `Scene`, `Entity` and `Input` stay concrete.
- **`ProjectSession`** holds an open project without a window, so saving, closing, undo and recovery are tested there and not in the GPU tests.
- **Physics:** what must not depend on when a frame is drawn, or on whether something is asked for, is compared between two runs of the same game.
- **Engine shaders** all go through what the backends do before the GPU gets them: HLSL to SPIR-V, reflection, and GLSL.

### `crimson_gpu_tests`

This runs the real backends, once with `--backend gl` and once with `--backend vk`. It needs a desktop, but opens only hidden windows, so nothing shows on it. `ctest --label-exclude gpu` skips it.

A few tests need shown windows, for swapchains, the window manager and the clipboard. They are tagged `[visible]`, are skipped by default, and run with `--windows visible`:

```bash
build/tests/crimson_gpu_tests --backend vk --windows visible "[visible]"
```

One of them, tagged `[clipboard]`, overwrites what was copied. `"[visible]~[clipboard]"` leaves it out.

- **Rendering:** draws into a target and checks the pixels with `ReadColorPixels`.
- **The editor:** smoke tests that drive the real `EditorApplication` frame by frame. The panels draw, but nothing clicks on them, except for the Game panel and the Project Settings.
- **The window and the desktop:** events, keys, the cursor and several windows at once. Where a locked cursor stays isn't checked, as a real cursor can't be moved from a test.
- **The import cache:** the whole run shares one, so the built-in assets are imported once. It is the folder `CRIMSON_CACHE` names, or else one of the run's own, and never the user's real cache.

Only the backends' own tests, `tests/backends/test_sdl_input.cpp` and `tests/gpu/test_desktop.cpp` and `test_windows.cpp`, include SDL, and `tests/pictures/picture.cpp`, which writes the PNGs with it.

## CI

[CI](../.github/workflows/ci.yml) runs on pull requests and on `main`, and a new push cancels the run it replaces.

| Job | Runs on | Does |
|:----|:--------|:-----|
| `conventions` | Ubuntu 24.04 | checks the branch name, commit messages and whitespace, like the [git hooks](#git-hooks). Only on pull requests. |
| `windows` | Windows, MinGW | builds Release, runs `crimson_tests`, packages a zip |
| `linux-package` | Ubuntu 24.04 | packages an AppImage, and checks that it starts |
| `linux-gcc` | Ubuntu 26.04 | builds Debug, runs both test programs, the [pictures](#pictures-of-the-editor) and the `[visible]` tests, and builds the engine without the editor |
| `linux-asan` | Ubuntu 26.04 | builds Debug with AddressSanitizer, runs both test programs and the `[visible]` tests |

- **No GPU on Linux:** Mesa renders on the CPU, with llvmpipe for OpenGL and lavapipe for Vulkan, on an Xvfb display. A bug in a GPU's driver won't show up there, so `crimson_gpu_tests` is still worth running locally.
- **Caches:** ccache, the Vulkan SDK, the Git LFS files, the downloaded Ubuntu packages and the import cache are kept between runs. The import cache's key is the commit, like ccache's. A run that finds only an older one still works, as an entry made from other inputs has another key and is only a miss. The Ubuntu mirror can be slow, so the package install stops after 15 minutes. Running the job again goes on from what is in the cache.

## Releases

Pushing a version tag starts a release:

```bash
git tag v0.1.0
git push origin v0.1.0
```

- [The workflow](../.github/workflows/release.yml) checks that the tag is on `main`, and runs all of CI.
- It then creates a draft on the Releases page, with the Windows zip, the Linux AppImage and the demo project.
- A draft isn't public, so it can be downloaded and checked before publishing it by hand.
- Every CI run also has the same packages to download from its page.

## Profiling

Crimson is instrumented with [Tracy](https://github.com/wolfpld/tracy): CPU zones, per-pass GPU zones on both backends, and a `Draw Calls` plot. To profile, run the editor and connect the [Tracy v0.14.1 viewer](https://github.com/wolfpld/tracy/releases/tag/v0.14.1) to `127.0.0.1`. The viewer version must match the `external/tracy` submodule.

Data is only collected while a viewer is connected, and the client only listens on localhost. Add zones with the macros in `crimson/core/profiler.hpp`. The profiler runs while a `ProfilerSession` from the same header lives, which the editor, the GPU tests and the pictures make at the start of `main`. A new program that runs profiled code needs one too.

## Pictures of the editor

`crimson_editor_pictures` writes a PNG of the editor for each of its scenarios, such as `inspector-list` or `console`, for looking at a change to the UI without clicking through it. The editor runs on a hidden window, so nothing shows on the screen, and on projects, settings and a layout of the program's own.

```bash
cmake --build build --target crimson_editor_pictures
build/tests/crimson_editor_pictures --list
build/tests/crimson_editor_pictures --backend vk                 # all of them, into build/editor_pictures/vk
build/tests/crimson_editor_pictures --out shots inspector-list   # one of them
```

- **The gallery** is parts of the UI layer on their own, without a project (`tests/pictures/gallery.cpp`), for seeing each in each state: the `gallery-*` scenarios show them at rest, with the pointer on one and with a list open. `Stage::Point` puts the pointer on an item, `Stage::SetPanelWidth` narrows a panel, and `Stage::Resize` gives the editor's window another size.
- **Comparing with a mockup:** the `Mockup` sample project has the names and places of the approved mockup, so `overview` can be laid beside it. Open the mockup in a browser at the scenario's window size and 100%, such as with `--headless --screenshot` of Edge or Chrome.
- **A scenario** is an entry of the table in `tests/pictures/scenarios.cpp`: a name, a window size, and what to do with a `Stage`, such as opening a sample project and selecting an entity. It does only what the editor's public interface and a user can, and finds buttons, rows and panels by their names, so it fails when one isn't there.
- **ctest** runs the scenarios on both backends, with the label `gpu`, so none stops working unnoticed. A run fails on an error that a scenario doesn't expect. They open projects that the program makes from the engine's own assets and a few files it writes, so they need nothing of `samples/`.
- **Not for comparing pixels:** views and highlights follow the clock, and the Console shows the time.

The screenshots in `docs/images/` are scenarios of their own, which `--docs` chooses, and ctest doesn't run them. They show a project that isn't in the repository: Crytek's Sponza as `assets/Sponza-master/SM_Sponzan.obj`, in `assets/scenes/main.scene` on an entity named `sponza`. The scenarios add their cameras and exposure themselves, and work on a copy of the project. The project manager shows where that copy is, so give a work folder without a user name in it, which has to be new or empty:

```bash
build/tests/crimson_editor_pictures --docs C:/CrimsonShots/Sponza --out docs/images --work C:/CrimsonShots/work
```
