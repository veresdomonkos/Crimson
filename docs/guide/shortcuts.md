# Shortcuts

For looking up what a key or a mouse button does in the editor.

## The Scene view's camera

The mouse has to be over the Scene panel when a button goes down.

| Input | Does |
|:------|:-----|
| Right mouse (hold) | look around |
| Right mouse (hold) + `W` `A` `S` `D` or arrow keys | fly |
| Right mouse (hold) + `Q` / `E` | fly down / up |
| `Shift` while flying | 3 times faster |
| Scroll while flying | change the speed |
| Middle mouse (hold) | pan |
| Scroll, or `Alt` + right mouse (hold) | zoom |
| `Alt` + left mouse (hold) | orbit |
| `F` | frame the selected entity |
| Click an end of the axes at the top right | look from that side. Another click on it looks from the opposite side. |
| Click the cube between the axes, or **Persp** or **Ortho** under them | switch between perspective and orthographic |

## The scene

| Input | Does | Where |
|:------|:-----|:------|
| Left click | select the icon, the collider outline or else the nearest mesh under the mouse, or nothing ([Gizmos](editor.md#gizmos)). A click inside an instance selects the instance. | Scene |
| `W` / `E` / `R` | the gizmo that moves / rotates / scales | Scene |
| `T` | **Edit shape**: handles on the selected entity's shapes, in place of the gizmo | Scene |
| `Ctrl` while dragging the gizmo or a handle | snap to 0.5 units, 15 degrees or a scale of 0.1. A handle moves in steps of 0.5 units. | Scene |
| `Delete` | delete the selected entity | Anywhere |
| `Ctrl+D` | duplicate it, right after it | Anywhere |
| `Ctrl+C`, `Ctrl+V` | copy it, and paste it after the selected one, where it was in the world | Anywhere |
| `Ctrl+Shift+V` | paste as the last child of the selected one | Anywhere |
| `F2` | rename it in the Hierarchy | Anywhere |
| Double-click | look at it in the Scene view, as `F` does | Hierarchy |
| `Esc` while dragging | cancel the drag | Anywhere |

`W`, `E`, `R`, `T` and `F` need the Scene to have focus. The rest work wherever the focus is, unless you are typing or a dialog is open.

## Number fields

| Input | Does |
|:------|:-----|
| Drag | change the number |
| `Shift` / `Alt` while dragging | ten times as much / a tenth |
| Click | type it |
| `Tab` while typing | on to the next field |
| `Esc` while typing or dragging | bring back the number from before |

## Anywhere

| Input | Does |
|:------|:-----|
| `Ctrl+S` | save the scene and the edited assets |
| `Ctrl+Z` | undo |
| `Ctrl+Y` or `Ctrl+Shift+Z` | redo |
| `Shift+Space` | the focused panel fills the window, and again for the layout as it was |
| `Shift+Esc` | take the keyboard and mouse back from the running game |

A text field that is being typed in has an undo, copy and paste of its own.
