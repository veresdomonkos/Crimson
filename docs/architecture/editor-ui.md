# The editor's UI

For someone who draws something in the editor: what a panel draws with, how it reaches the screen, and the rules for how it looks. What panels do is in [The editor](editor.md).

## The layer

`crimson_editor_ui` (`editor/ui/`) is the only code in the editor that knows ImGui and ImGuizmo. They are private to it, so a panel that includes `<imgui.h>` doesn't compile. This is how Unreal keeps Slate in modules of their own. **A widget that a panel needs goes into the layer.**

| Header | Has |
|:-------|:----|
| `panel.hpp`, `workspace.hpp`, `commands.hpp` | the panel framework: docking, menus, shortcuts |
| `widgets.hpp`, `layout.hpp`, `menus.hpp`, `window.hpp` | text, buttons, fields, rows, trees, tiles, popups |
| `property_fields.hpp` | the Inspector's rows (`ui::props`) |
| `reference_field.hpp` | the frame of a field that names something else |
| `bars.hpp`, `split_view.hpp` | a panel's toolbar, footer and path, what stands in a tab's line, and two panes with a dragged line |
| `cards.hpp` | what lies over the rest: a bar of tools and a card of numbers on a picture, and a notification |
| `dialog.hpp`, `pages.hpp` | a dialog, and the pages of the settings windows |
| `axis_widget.hpp` | the axes in the corner of the Scene view, and the name of its projection under them |
| `painter.hpp`, `drag_drop.hpp`, `gizmo.hpp`, `input.hpp` | drawing by hand, dragging, ImGuizmo as one call, the last item and the mouse |
| `editor_theme.hpp`, `icons.hpp` | what a panel may name of the colors and sizes, and the icons |
| `src/look.hpp`, private | every measured size, state color and duration of the look |

The widgets for assets and entities are the editor's, as the layer knows neither: `AssetField` and `EntityField`.

## How it is drawn and fed

**The engine doesn't link ImGui and has no UI concepts.** `EditorApplication` holds one `ui::Host`, which owns the context and two pieces of glue:

- **`ImGuiPlatform`** turns the window's events into ImGui's. While a text field is typed in, the window is asked for text at its cursor. A key without a `Key` never reaches ImGui, though what it types does.
- **`ImGuiRenderer`** records ImGui's draw data as an `Overlay` pass, through `GpuResourceManager` and `FrameRecorder` like any other code. It has one material for all of the UI, and each draw sets its texture with `MaterialProperties`.

An `ImTextureID` is a `TextureHandle`, so showing what a pass drew or an asset needs no registering, and a texture can be destroyed without telling ImGui.

**A frame:** the UI is built first (`Host::Build`), then the mode records the scene (`Record`), then the UI's pass (`Host::RecordPass`). The UI goes first as it decides what is seen, so a panel that comes to the front, and what a panel changed, is drawn in the same frame. The gizmo's drag is the exception: its edit waits until after the frame, as its handles were drawn where the entity was.

**Images are made on request.** Thumbnails and icons are [caches](assets.md#gpu-copies) that make only what was asked for, between frames, so an image shows from the frame after it was first drawn.

## The look

The look is that of an approved mockup, measured in a browser and written down in two places: what a panel may name in [`editor_theme.hpp`](../../editor/ui/include/crimson/editor/ui/editor_theme.hpp), and the rest in [`look.hpp`](../../editor/ui/src/look.hpp), which only the layer includes, so a panel can't tune a pixel by itself. A panel writes no color, spacing, radius or font size of its own, and `tests/editor_ui/test_editor_theme.cpp` checks their sources for it. The same test checks that text has a contrast of 4.5:1 or more on what it rests on, and that what can be clicked is 24 px or more.

| Editor | What Crimson takes from it |
|:-------|:---------------------------|
| **Unity 6** | Inspector rows and component headers, and a color for each kind of asset |
| **Godot 4** | a few levels of surface, the accent kept for focus and selection, and flat tabs |
| **Blender** | dense spacing, 1 px splitters, and regions told apart by contrast rather than by lines |
| **JetBrains IDEs, New UI** | a 13 to 14 px body, grey hovers, an underline on the active tab, and monochrome muted icons |

- **Hovers and presses are grey,** never the accent.
- **The accent** marks selection, focus, ticks, the active tab's line and primary buttons, and nothing else. Drag and drop targets and the docking preview are focus, so they use it too.
- **Surfaces** go back to front as `AppBackground` (the dock space, the top line and the status line), `PanelBackground` (panels and their tabs), the grey of fields, buttons and component headers and `PopupBackground` (popups, menus and notifications).
- **One radius** for the corners of fields, buttons and tiles. Popups are rounder, a tool's button a little less round, and a row, a window that floats and the card over a picture are square. Borders and splitters are 1 px.
- **Spacing comes from the scale,** `SpaceXS` to `SpaceL`. Widths that depend on the text, such as a field that fits 12 characters, are in ems: `ui::FontSize() * 12.0f`.
- **Three type sizes and two weights:** `FontBody`, `FontSmall` and `FontHeading`, in Regular and Bold.
- **One icon size.** An icon is muted unless it carries meaning: a status, a kind of asset or an axis.
- **Sizes are at 100%.** The style scales them by the UI's scale. A token used outside of the style, such as a margin, goes through `Scaled`.
- **The UI's scale** is the **UI Scale** of the Preferences, not the system's scaling, which makes the editor too big on a laptop. Auto goes by the screen's height in pixels: 100% below 1600, 125% from 1600 and 150% from 2160. A change applies between frames: the style is made again from ImGui's own, as scaling what was scaled adds up, and the sizes that are kept in pixels follow by the ratio (`src/rescale.cpp`).

**Fonts:** IBM Plex Sans, whose digits are all of one width, in its static Regular and Bold files, drawn at 14 px and rasterised at the UI's scale, so text stays sharp at 150%. ImGui sizes a font by its ascent and descent, where a browser and the mockup use its em, and Plex's are 1.3 em together. So the letters are enlarged by 1.3 while the line stays 14 px, which keeps the heights of rows and fields. ImGui has no line spacing, so wrapped lines stand closer than in a browser. The [Lucide](https://lucide.dev) icons are merged into the font, so a label can hold an icon.

**One tooltip delay,** ImGui's normal one, for everything that has a tooltip. While something is dragged none shows, so a tooltip is always made with `ui::Tooltip` and not with ImGui's own.

## States and surfaces

**One place turns a state into a background,** `DrawSurface` in [`src/surface.cpp`](../../editor/ui/src/surface.cpp). A widget says what it is (a row, a field, a button, a tile) and the state of its item, and gets the fill and the color of the text on it. A panel has no call that fills a rectangle or names a highlight, so it can't pick one of its own, and a new widget looks like the rest by asking.

- **Only what can be pressed lights up.** The state is read from the item, so a label and a disabled item never do.
- **Selected wins over hovered.**
- **Grey text gets lighter on a lit surface,** as it would fall under 4.5:1 there.
- **Text that is cut off** ends in "..." and shows all of itself in a tooltip.

## Transitions

There are three, written by hand in [`src/motion.cpp`](../../editor/ui/src/motion.cpp): the line under the tabs slides to the tab that comes to the front, a dialog fades in, and a notification slides into its place. What was done by keyboard waits for none of them. Nothing else moves: hovers, ticks and popups change at once. Their durations are in `look.hpp`, and panels know nothing of them.

## The window's layout

`ui::Workspace` draws the whole window: the line at the top with the menus and the play buttons, the dock space, the status line and the panels. The mode says what goes in them (`SetToolbar`, `SetStatus`).

- **The tabs** are taller than ImGui's, and only their name and the line under the one in front say which that is. Docked panels have no close button, and are closed from **View**.
- **The sides keep their pixels** when the window is resized, and the Scene takes the change. A panel is docked by its `DockSlot`, which also says how small it can get.
- **The default layout** has the right side over the whole height, and the bottom from it to the left edge, under the left side and the Scene.
- **A tab's line can hold a panel's controls** (`PanelInfo::HeadControls`), right of the tabs while the panel is in front, such as the Game view's. They are added to the dock node's window, which draws the line. A click on one so moves the focus off the panel, which ends the game's input.
- **ImGui draws no docking targets or preview.** Its colors for them are transparent, and `src/dock_targets.cpp` draws ours over them, at the places where ImGui reacts, which it asks for. Which one is pointed at repeats ImGui's test, so both have to change with an update of it.
- **Least sizes are the layer's** (`src/dock_limits.cpp`), as ImGui has one for every docked window. While a splitter is dragged the pointer is held where it would make a panel too small, so nothing is drawn smaller and then corrected. In a window too small for all of them the right side gives way first, down to its least, then the left one, and only then the Scene. What a side gives up isn't remembered, so it comes back with the window. A panel that floats out of the dock has one least size for all, as ImGui takes it from the style in the frame's start.
- **When the window is resized,** open menus and popups close and dialogs are centered again (`src/window_resize.cpp`).
- **The editor's window has a smallest size,** 900x600 times the UI's scale, and never more than fits on the monitor. Some Linux window managers ignore it, so the layout works below it too.

## Menus

The bar's menus, submenus and context menus look alike, and `src/menu_lines.cpp` is the one place that draws their lines. ImGui's own item is under each line, so the mouse and the arrow keys, Enter and Esc work as in its menus. A menu is made of `ui::MenuItem`, `ui::Menu` and `ui::MenuSeparator`.

- **A context menu leaves out what never applies** to the thing it is of, and dims what only isn't possible now. A dimmed line doesn't light up.
- **"..."** follows what opens a dialog.
- **Only what makes something has an icon,** in the color of its kind. A command says it with `Command::Icon`, and `SubmenuIcon` for the line of the submenu it is in.
- **View** ticks the panels that are open, and dims the only panel of a tab head, which would leave nothing there.

## Which widget

- **A line of a list** is a `ui::ListRow`, in a popup too, and a line of a tree a `ui::TreeRow`. Both are as wide as their window, so what can be clicked is the whole line.
- **What is open in a tree is the caller's.** `TreeRow` draws it as told and reports a click on its arrow (`Toggled`), so a panel can open rows for a ping, a search or a drag, and keep them by its own ids.
- **Every drag has the same label** at the pointer, drawn by the host after the UI (`src/drag_label.hpp`), fainter where nothing takes it, and `Esc` ends it. A source says only the label's text and icon. A list's own entry has no payload, so the layer names it: what its reference field shows, or else the list and the number.
- **A button that is only an icon** in a toolbar is a `ui::ToolButton`, one that says its name a `ui::ToolTextButton`, and one that acts once on a field's surface a `ui::IconButton`.
- **Text that is read at length** is a `ui::Paragraph`, which has more room between its lines than `WrappedText`.
- **A question before something is done** is a `ui::Dialog`. A button says its role, and the dialog orders and colors them: `Enter` presses only the main one, never one that deletes or discards, and `Esc` only Cancel. A name it asks for shows at once why it can't be.
- **The main action of anything else** is a `ui::PrimaryButton`, and there is only one.
- **The Project Settings and the Preferences** are floating panels, which don't dock and open in the middle each time. They look as a panel that floats, with a tab head and a line all around, and have a least size (`PanelInfo::MinSize`) down to which their pages hold. Their pages are made with `ui::page`.
- **A setting that is on or off** as a button is a `ui::ToggleButton`, or a `ui::TintedToggle` if it takes the color of a status.
- **A number** is a `ui::props::NumberField`, never ImGui's drag field. A slider of a value has one next to it (`props::Slider`, or `props::SliderField` outside the rows), so the value can be typed too. `ui::SliderTrack` alone is for what nobody types, such as a tile size.
- **A reference to an asset** is an `AssetField` and one to an entity an `EntityField`, never a combo. When disabled, a click on the name still shows what it is.
- **A popup with a search over a list** is a `ui::SearchPopup`: it places itself by what opened it, and has the search, the list's lines and tiles, and reports the arrow keys and `Enter`. What is lit or chosen is the caller's.
- **What adds to a panel's end** is a `ui::AddButton`.
- **A long list** draws only the rows on screen, with `ForVisibleRows`.
- **A grid of things** is `ui::Tile`s in a `ui::TileGrid`, which wraps them. A tile draws itself, parts of a source included, and tells a click on it from one on its arrow.
- **A panel that is flush** with its window (`PanelInfo::Flush`) has its lines and panes reach the edges.
- **What is drawn by hand,** such as a picture, goes through `ui::Painter`.
- **Items in a `Row`** share a line. A row only places the items of the window it was started in, so a tooltip drawn in the middle of it isn't pulled onto its line.

A view that has no picture to show, such as the Game panel without a camera, says so with `ui::ViewMessage`: darker than the panels, in the middle, with what to do about it.

## The Inspector's rows

- **Grey means that it can't be changed,** and nothing else is grey. An asset field that is empty or has an engine asset draws normal text. A read-only text can still be selected and copied.
- **A section** has a line over it across the panel, and a bold name after its arrow and an icon in the color of what the component makes an entity.
- **The rows are drawn by `ui::props`,** not a table. Labels don't light up. The label column is as wide in every panel, is dragged by its right edge, and leaves the values their room (`ClampLabelWidth`). Its width isn't saved.
- **A narrow panel** puts a vector's fields under its label, and drops the slider beside a number field.
- **A label says what it is for** on hover, and first its name if that is cut off. A field's tooltip is given to its row with `NextTooltip`, as the value has tooltips of its own.
- **A number is never rounded to fit,** nor written as a power of ten. A field shows the value's own digits (`NumberText`, the shortest text that reads back as the same float), and where they don't fit it cuts them at its edge and fades the cut end, so a cut number doesn't pass for a whole one. The whole value is then in a tooltip on hover, and in a bubble from the first time it doesn't fit during a drag until the drag ends.
- **`NumberField` drags with ImGui's `DragBehavior`** and types with `TempInputText`. It adds what ImGui doesn't have: Alt for a tenth of the speed, a comma for a point, and Escape also while dragging. Escape puts the value from before back, so the edit leaves no undo step.
- **What can only be read** is in a `ui::ReadOnly`, which greys it less than `ui::Disabled` does. Labels stay as they are.
- **Lists fold.** `BeginList` draws a line with the arrow, the name and the count, and a thin line left of the entries under it. Names and fields in a list stand where those outside of it do.
- **A list is `Fixed` or `Editable`.** A fixed one has its entries' names, such as a mesh's material slots or a struct's fields. An editable one has a + in its header, and each entry a grip, a number and an x, which `NextEntry` puts around the next row.
- **A list only says what was asked of it.** `EndList` returns a `ListEdit` (add, remove, move), and the caller does it (`ApplyListEdit`), so the layer knows nothing of what the list holds.
- **Text fields** have no length limit. An image preview fits the width and is never taller than it is wide.

The rest of the toolbar ([#114](https://github.com/veresdomonkos/Crimson/issues/114)) and the empty, loading and error states ([#115](https://github.com/veresdomonkos/Crimson/issues/115)) are to take their surfaces and status colors from these tokens.
