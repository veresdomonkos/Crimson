# The editor

For someone who changes the editor: what lives how long, what a panel may do, and how the Inspector and play mode work. How things are drawn is in [The editor's UI](editor-ui.md), and changing things with undo in [Undo and recovery](undo.md).

## What lives how long

`EditorApplication` owns what lives for the whole run (the UI, input, the recent projects, the user's settings) and shows one `AppMode` at a time. It opens its window from a `Desktop` that `main` makes and keeps alive longer. Modes are swapped only between frames, so a mode can free its GPU resources when it is destroyed.

- **`ProjectManagerMode`** is shown on start. `--project <folder>` skips it.
- **`ProjectSessionMode`** is the editor with one project open. Its session, scene renderer and panels live and die with it.
- **`ProjectSession`** is the open project without a window or a GPU: the assets, the scene, undo, the selection, saving, closing, recovery and play mode. The mode draws it, and the dialogs ask it what to do. That is why most of the editor is tested without a window.

## Projects

A project is a folder with a `project.crimson` file and an `assets/` folder. `project.crimson` has the project's name and version, which are read with no assets, and `settings`, which are read once the assets are there. Its references are treated like those in asset files.

- **Each setting is read on its own.** Input actions or physics settings that can't be read, after a typo in an edited file, are kept as they were (`UnreadableSection`) and written back. Their page says what is wrong, and a game runs without them until the file is corrected.
- **What is still the starter's isn't in the file,** so that opening a project doesn't change it.
- **The main scene,** which a built game starts with, is shared. The scene the editor opens is per user.
- **The engine's shader headers** are copied into the project's `.crimson/` folder on each opening, and listed in `shadertoolsconfig.json`, for code editors with HLSL Tools.

## Panels

A panel derives from `ui::Panel` and shares an `EditorContext` with the others. It reaches everything through the context's `Session`, which gives a `const Scene&` and a `const AssetManager&` to read, and a `SceneEditor` and an `AssetEditor` to change them. **So a change that undo doesn't know of doesn't compile.**

- **Changes that destroy what the UI shows wait.** The UI is built before the scene is drawn, so what it shows may not go until the frame is submitted. `EditorContext::Deferred` runs after it. Undo and redo wait too, as they can create entities.
- **A panel's title is its key in `imgui.ini`,** so it never changes. Its slot is an area of the default layout. One that a saved layout doesn't know docks next to another of its slot. A dock space with a new name starts everyone from the default layout.
- **Which panels are closed** is in `settings.json`, as ImGui doesn't save it.
- **A floating panel** is a dock node of its own, so it has the same tab head as a docked one.
- **A panel that fills the window** leaves the layout untouched: the dock space is only kept alive, and the panel is drawn a second time in a window over it, with its own window's ids and state.
- **Commands** have a menu path, a priority, shortcuts and an action, and the workspace builds the main menu from them. One given to the workspace is global. One that a panel adds is in the menu while the panel is open, and its shortcut fires only while it has focus. Menus and items come in the order of their priority, with a separator after a gap of more than 10, as in Unity's `MenuItem`.
- **Shortcuts while typing:** one with Ctrl goes through ImGui's routing, so an active text field keeps those it uses, while `Ctrl+S` still saves. One without Ctrl or Alt never fires then.

What isn't plain from a panel's code:

- **Scene** and **Game** have a `ViewTarget` each, and only a visible panel is drawn. The Game's follows the size of the picture once that stayed the same for a moment, as each size costs new pipelines, and is drawn scaled until then.
- **Looking through a camera** pauses the editor's own camera without moving it, so turning it off puts the view back. `SceneView` is what rendering, picking, drops and the gizmos all ask for the view.
- **Clicking inside an instance** in the Scene view selects the instance, as what is inside can't be changed.
- **The Hierarchy** selects a row when the mouse is let go on it, so that dragging one into a field leaves the Inspector on what was selected.
- **Where a drop in the Hierarchy goes** is a pure function (`hierarchy_drop.hpp`) of the rows as shown, the mouse's height and the wanted level, so that every place of a tree is tested. The panel only draws the line and does the move.
- **Assets are dropped by the same code** in the Scene view and the Hierarchy (`asset_drop.hpp`), so both take the same ones.
- **The commands on the selected entity** are the workspace's and not the Hierarchy's, so their keys work before any panel was clicked.
- **The Console** can be logged to from any thread: entries wait in a queue until it is drawn. Where a shader's error is in its file is read from the logged message (`shader_error.hpp`), and a test compiles a broken shader, so that a change in the compiler's wording shows.
- **The Scene and Game views** (`CameraViewPanel`) resize their targets while they are drawn, before the picture is added to the frame, so a resized or maximized window never shows a stretched picture.
- **The frame's numbers** are over the Game view and not in a panel. They are of the whole frame, the editor included.
- **Project Settings** are edited in a draft, which is saved once nothing is being edited. A section with a name that can't be stays in the draft and doesn't keep the others from being saved.

## The Inspector

Each entity's component and each asset is drawn by one `InspectorView`, from what its type registered: its fields, then what its plugin adds, and for an imported asset its **Import Settings**. Rows are drawn by the kind of the value (`DrawValue`), so a type of your own gets the same ones.

**Custom code is a `TypePlugin`:** sections of its own, a field drawn its own way at its place (a mesh renderer's materials), reacting to a field that changed, setting what follows from one, opening the asset, a thumbnail, what a drop in the Scene view does, its [gizmos](#gizmos). `MakeTypePlugins()` lists them, and a type without one is drawn from its registration alone.

- **Things are drawn on a copy** and written back only if it is different afterwards, so a frame that changes nothing is no edit.
- **Import settings are a draft** until **Apply**, which is one undo step. The draft is dropped when the applied settings change underneath it, as undoing an Apply does.
- **What a material's shader doesn't have** is taken away once the shader's picker is closed, and not while one looks through the list.
- **The picker** is one `PickerWindow` for assets and entities, which knows of neither. It and Add Component (`AddComponentMenu`) are both a `ui::SearchPopup`. A choice applies at once, and Escape puts back what the field had. It closes once the field that opened it isn't drawn, and each selection's fields have ids of their own, so a choice never reaches another selection's field.
- **What came from a sub-asset** is called by its own name with its source's file, as the same name is in several models.

### Rotations

A rotation is shown and typed as angles in degrees, turning around X first, then Y, then Z (`rotation_angles.hpp`). Only the editor has angles, and what is stored is never rounded for them.

- **Round angles are shown round.** A quaternion of floats doesn't give back exactly 90, and near 90 degrees around Y, X and Z can come out half a degree off. So of the angles that give the same rotation, but for the rounding of floats, `ToDegrees` gives the roundest and smallest: 120 around Y is (0, 120, 0) and not (180, 60, 180). At 90 degrees around Y, where X and Z turn around the same axis, all of it is in X.
- **What that costs:** a third decimal can be lost from about 75 degrees around Y on, and a second from about 88.5, such as (12.31, 89, 56.71) as (12.3, 89, 56.7).
- **Typed angles stay as they were typed,** like 270 or 400, while they give exactly the rotation the value has. The UI's storage keeps them until the editor closes. They also keep a drag going past the angle where the small ones would jump.
- **The gizmo keeps the rotation it doesn't change.** It takes a matrix apart on every frame of a drag, and that rounding would add up.

## Gizmos

A component's gizmos come from its `TypePlugin`, so a game without the editor has none of them, and a new component needs nothing in the Scene view. Drawing and editing are two virtuals: `DrawGizmos` gets the component const, for the selection or for every entity, and `EditGizmos` gets a copy of it, for the selected one while the tool is Edit shape, which is saved as an edit when a handle moved.

- **`Gizmos` only records** lines and icons in the world (`GizmoList`), with nothing of the GPU. The same list is drawn, clicked in and tested.
- **Why not ImGui:** it can't be hidden by the scene's depth. And not the scene pass, which is tone mapped.
- **The overlay pass** (`GizmoRenderer`) draws over the Scene view's finished picture, after the outline, and its shader fades what the scene's depth hides. So `SceneTargets`' depth is sampled, and the scene is depth tested into it with or without tone mapping. A line counts as a little nearer than it is, as a collider often lies right on its mesh. An icon fades as a whole, by the depth at its middle.
- **Handles are ImGui's,** never faded. They have a tool of their own, **Edit shape**, which shows no move, rotate or scale gizmo: on the same entity the two were in each other's way. A drag follows the line the handle was grabbed on, as dragging a box's side moves the box's center, and the handle's origin with it.
- **A click** goes to a handle or the gizmo, whichever the tool has, then an icon, an outline that no mesh hides, and last a mesh, by its triangles (`Scene::Raycast`).
- **A collider is drawn by what physics goes by:** `DimensionsOf` and `CenterOf` of the scene library, and `HullEdgesOf` of the physics library for a mesh under a body that physics moves. The editor keeps a mesh's edges until the mesh changes.
- **The list is rebuilt and uploaded every frame.** A detailed mesh collider that physics doesn't move is slow, as each of its edges is a line: about 17 ms to build for 100,000 lines. What showing every collider of a large scene costs hasn't been measured.

## Play mode

Play copies the open scene into a second one and runs a [`Game`](running-a-game.md) on the copy (`PlayMode`). The session shows one of the two, each an `EditorScene`: a scene with its `SceneEditor`. So panels ask the session as always, and don't ask whether the game plays.

| What | While playing |
|:-----|:--------------|
| Hierarchy, Inspector, Scene Settings, Scene view | the running scene, editable, without undo. The empty entity at its top isn't shown (`GetListed`), and new entities go under the open scene's top (`GetTop`). |
| assets, project settings, files | the real ones, and changes stay. Edits can be undone back to Play. |
| saving, recovery | the edited scene, never the running one |
| opening another scene, or the open one's file is deleted | play stops first |
| the scene's file changed on disk | the edited scene is read again, or the question comes, and the game goes on with its copy |

- **The selection** goes to the same entity of the other scene at Play and at Stop, by its id.
- **Play and Stop wait** until nothing is being edited.
- **Editing a body's transform teleports it** (`SceneEditor::SetAfterWrite`), as physics would put it back.
- **The game's services** are the `AssetManager`, a `WindowInput`, an `InputService` and `Physics`. The last two have the project's settings as they were at Play. Paused, it runs one fixed step when asked.

**Who has the keyboard.** The game has it after a click into the Game panel, from when the button is let go, until `Shift+Esc`, another panel is focused or the game stops. Its `WindowInput` is a copy of the window's, and empty otherwise, so no key stays pressed. Meanwhile key presses and typed text don't reach the UI (`AppMode::TakeEvent`), so that `Ctrl+Z` in the game never undoes in the editor. Releases do, for a key that went down before to come up there.

## Files it keeps

| Where | What |
|:------|:-----|
| `%APPDATA%/Crimson`, or `~/.config/crimson` | `imgui.ini` (the layout), `recent_projects.json` (with the scene each was last on), `settings.json` (the preferences, and how the panels were left) |
| `%LOCALAPPDATA%/Crimson/Cache`, or `~/.cache/crimson` (`$XDG_CACHE_HOME/crimson` if it is set) | what importing the engine's own assets made. `CRIMSON_CACHE` names another folder. |
| a project's `.crimson/` | `cache/`, `recovery/`, the shader headers, `editor.json` (the Assets folder, the folded components, and each scene's camera and closed entities) and `preview.png` (the Scene view's last picture, for the project manager) |

The two files of how things were left are written when a project closes and with the rhythm of the recovery copy. None of it goes through undo, so it never marks a scene as changed.
