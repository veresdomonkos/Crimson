# The editor

For someone who builds scenes: what each panel is for, and how instances, Play, saving and undo work. The keys are in [Shortcuts](shortcuts.md).

## Panels

| Panel | What it's for |
|:------|:--------------|
| **Scene** | the scene, with a gizmo on the selection. A bar over the picture's top left corner has the tools (move, rotate, scale and **Edit shape**), the gizmo's axes, a camera button that looks through the selected camera, and the [Gizmos](#gizmos) menu. |
| **Game** | the scene through its main camera, also without **Play**. At the end of its tab's line are the picture's shape, 16:9 at first or **Free**, 16:10 or 21:9, and **Stats**, which puts the frame's draw calls and triangles in the picture's corner, the frame times too while the game runs, and **More** the rest. |
| **Hierarchy** | the entities, and which is under which |
| **Inspector** | the selected entity or asset |
| **Assets** | the project's files |
| **Console** | everything the engine logs, with the selected message in full beside the list, or under it in a narrow panel. Right-click a message to copy it, and double-click a shader's compile error to open the line in the script editor. |
| **Scene Settings** | ambient light, the main camera, exposure and tone mapping, saved with the scene |
| **Shadow Map** | what the lights see. Closed at first. |

**Edit > Project Settings** has what everyone on the project shares: the main scene, which a built game will start with, the [input actions](input.md), and gravity and the [collision layers](physics.md#layers). They are saved at once and can be undone. **Edit > Preferences** has what is only yours, such as the program that shaders open in and how big the editor is drawn. Both are windows over the editor, with their pages on the left.

**UI Scale** in the Preferences applies at once. **Auto**, the default, goes by the screen's height and not by the system's scaling: 100% below 1600 pixels, 125% from 1600 and 150% from 2160.

**VSync**, also in the Preferences, is on at first and matches the editor's frame rate to the display's. Off, it draws as fast as it can, and the picture may tear.

**View** closes and opens the panels, except the last one of its place, and has **Reset Layout**, which puts every panel back where it starts, also one that floats, and opens and closes them as at a first start. Drag a panel's edge to resize it, or its tab to move it, also out of its place to float over the editor. Double-click a tab, or press **Shift+Space**, for that panel to fill the window, and again for the layout as it was. A right click on a tab has **Close** and **Fill Window**.

The editor keeps how you left it: the layout and the tabs in front, the closed panels, the Scene view's tool, the Gizmos menu, the Game view's shape, the Console's filters and the sizes you dragged. Each project also keeps the Assets folder, the folded components, and for each scene its camera and what you closed in the Hierarchy. A scene opened for the first time is seen whole.

The line at the bottom of the window has the last message and, once there are any, how many errors and warnings were logged. A click on the count opens the Console. Errors, and what the editor reports, also show as notifications in the bottom right corner until they fade out or are closed with their x. A click on an error or a warning opens the Console. The title of the window names the project and the scene, with a `*` while the scene has unsaved changes.

## Entities

A scene is a tree of entities, all under one at the top. That one is called what the scene's file is, until you give it another name. An entity moves with the one it is under.

- **The icon** of an entity says what it is: a placed scene, a camera, a light, a mesh, something only physics sees, or nothing yet. Point at it for the list of its components.
- **Double-click** an entity to look at it in the Scene view, as `F` does. `F2` renames it in its row.
- **Drag onto a row** to put an entity under it, or **between two rows** to move it there. It stays where it is in the world.
  - A line shows where it goes and how deep. At the end of a group, move a little right to go into it, or left to leave it.
  - Hold it over a closed entity to open it. `Esc` cancels.
- **Drag an asset** into the Hierarchy to make an entity at that place, as far as the Scene view takes it. A material dropped onto an entity is given to it.
- **Add Component** at the end of the Inspector gives an entity something to be: a light, a camera, a mesh, a collider. Type to search, choose with the arrow keys and `Enter`, or click. Point at one to see what it does. What the entity already has is listed, but can't be picked.
- **What a component has:**
  - Drag a number to change it, or click it to type one, with a point or a comma. `Esc` brings back what it was. A number that doesn't fit is cut off, with its end faded, and shows in full when you point at it.
  - Drag the right edge of a label to make the labels' column wider or narrower.
  - A list takes a new entry with **+**, loses one with its **x**, and is put in another order by dragging an entry's grip. Each is one undo step. Where a list's entries have names, such as a mesh's materials, they stay as they are.
  - Right-click a field to reset it to its default.
  - Right-click the component's title for **Copy Values** and **Paste Values**, or **Paste as New Component** on an entity that lacks it.
- **Pick an asset or an entity** with the button next to a field, or drop one on it. A click on its name shows where it is. A field that asks for a component takes only entities that have it.
  - The picker opens under the field, with a search over names and where they are from. A choice applies at once, so the arrow keys try one after another. `Enter` or a double-click keeps it, `Esc` brings back what was.
  - Assets are shown as a list or as pictures, by the two buttons beside the search, and each kind of asset keeps its own.
- **The checkbox left of the name** switches an entity off, with all that is under it.
- **Copy and paste** works between scenes and between two editor windows.

A camera and a light point along their -Z axis. The main camera is the one chosen in Scene Settings, or else the first active one in the Hierarchy.

## Gizmos

The Scene view shows what has no picture of its own. The Game view shows none of it.

| What | Shape | Handles with **Edit shape** |
|:-----|:------|:-------------------------------|
| **Camera** | what it sees, in the Game view's shape | none |
| **Directional light** | parallel rays, the way its light falls | none |
| **Point light** | a sphere | its range |
| **Spot light** | its cone, with the inner angle faint | its range, and its outer and inner angles |
| **Collider** | where physics has it: a box, sphere or capsule, or a mesh's triangles, or its convex hull under a body that physics moves | a box's sides, a radius, a capsule's height |
| **Trigger** | the same, in a colour of its own, and a mesh always as its convex hull | as a collider's |

- **A sphere,** of a point light or a collider, also has its outline as you see it, unless you are inside it.
- **Cameras and lights have icons,** one for each type of light. What is behind geometry is faint, and an icon can still be clicked there.
- **Click** an icon or a collider's outline to select its entity. An outline behind a mesh loses to the mesh.
- **Edit shape** (`T`), the tool after move, rotate and scale, puts handles on the selected entity's shapes, in place of the gizmo. With the other tools there are no handles.
- **Drag a handle** to change the value. A handle on a side that faces away is faint. A box's side moves and the opposite one stays, so **Size** and **Center** both change. A spot light's inner angle has its handles between the outer angle's. It stops at the outer angle, which pushes it along when dragged inward, and a drag stops short of 0, which the Inspector takes. `Ctrl` moves in steps, and a drag is one undo step.
- **The Gizmos menu** has **Show gizmos**, and for each type an **Icon** switch and its shapes: **Off**, which also hides the handles, **Selected**, which is the selection and what is under it, or **All**. Everything is on and **Selected** at first, and it is yours, not the project's.

A mesh collider that physics doesn't move is drawn with every edge of the mesh, so a detailed one makes the Scene view slow while its shapes show.

What is inside an instance has no handles, and the camera that is looked through draws nothing.

## Scenes in scenes

Any scene can be placed in another one. That is how a reusable piece is made.

- **Make one** by dragging an entity from the Hierarchy to the Assets panel. It becomes a scene file, and an instance of that takes its place.
- **Place one** by dragging a scene from the Assets panel into the Scene view or the Hierarchy. A model is placed the same way.
- **Change it** with **Open Source** in the instance's Inspector, or **Open** in the Assets panel. Every instance follows.
- **Unpack** in an instance's menu makes its entities ordinary ones of this scene. They no longer follow the file.

An instance has a name, a transform and an on/off switch of its own. Nothing else of it can be changed from outside yet ([#20](https://github.com/veresdomonkos/Crimson/issues/20)): to add to one, put both under an entity of your own.

## Play

**Play**, **Pause** and **Run one step** are in the middle of the top line, and **Play** turns into **Stop** while the game runs. Play brings the Game view to the front, and Stop goes back to the Scene view if that was in front before, unless you picked a tab while the game ran.

- **A copy runs,** unsaved changes included. The Hierarchy and the Inspector show the copy, and what you change in it is gone after **Stop**. Those changes can't be undone.
- **Assets and settings are real.** A material or a project setting that you change while playing stays changed.
- **A click into the Game panel** gives the game the keyboard and the mouse. `Shift+Esc` takes them back, which the end of the tab's line says while the game has them.
- **Input actions, gravity and collision layers** are read when Play starts.
- **Saving** saves the scene as it was edited, never the running copy.

What runs is physics. Code of your own can't yet, see [Game code](game-code.md).

## Undo, and what is saved when

`Ctrl+Z` undoes the last change, whether it was to the scene, a material, an asset's import settings or the project's settings. A whole drag, or a name you typed, is one step, and the last 100 are kept. Opening another scene starts over. File operations in the Assets panel, like rename and delete, can't be undone.

| What | Is saved |
|:-----|:---------|
| the scene, materials, physics materials | with **Save All**. A `*` marks an unsaved asset. |
| import settings | with **Apply** in the Inspector, which imports the asset again |
| project settings, preferences | at once |

- **After a crash** the editor offers the scene's unsaved changes when you open it again: **Restore** or **Discard**. A copy is kept every 30 seconds, and when Play starts. Unsaved materials aren't covered ([#146](https://github.com/veresdomonkos/Crimson/issues/146)).
- **If a scene's file changes on disk,** say after a `git pull`, the editor reads it again. With unsaved changes it asks first whether to keep yours.
