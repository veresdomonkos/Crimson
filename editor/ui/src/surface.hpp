#pragma once
#include <optional>

#include <imgui.h>

#include "crimson/editor/ui/types.hpp"

// The only place a state becomes a background, so that rows, fields, buttons and tiles can't drift apart again.
namespace crimson::editor::ui
{
    // What the pointer and the keyboard are doing with a thing, and what it is
    struct ItemState
    {
        bool Hovered = false;
        bool Held = false;
        bool Selected = false;
        bool Focused = false; // it is being typed in, or what it opened is open
        bool Enabled = true;
    };

    // The state of the item added last. Only what can be pressed lights up: what has no id, such as a line of text, and
    // what is disabled is never hovered or held.
    [[nodiscard]] ItemState LastItemState(bool selected = false);

    // The state of an item that is yet to be added, by its id, for what draws its background before itself. The hover is
    // of the frame before.
    [[nodiscard]] ItemState NextItemState(ImGuiID id);

    enum class Surface
    {
        Row,         // of a list or a tree, square
        MenuLine,    // of a popup
        Field,       // that is typed or picked in
        FieldButton, // at the right end of a field
        Check,
        Button,
        MainButton,  // the one filled button of a dialog
        DialogButton, // the others of a dialog, on its lighter background
        KeyCap,      // a key or a button of a gamepad, and a small choice
        Cell,        // of a table that is clicked
        Tool,        // an icon in a bar, with no background at rest
        RowButton,   // an icon in a row, such as the x of a list's entry
        Tile,
        SourceTile,  // of what is unfolded to its parts
        Part         // a tile of what an import made
    };

    // Nothing for a surface that has no background in the state
    [[nodiscard]] std::optional<Color> SurfaceFill(Surface surface, const ItemState& state);

    // The colors of the text that reads on the surface as it is drawn
    struct SurfaceText
    {
        Color Text;
        Color Muted;
    };

    SurfaceText DrawSurface(const Rect& rect, Surface surface, const ItemState& state);

    // The soft shadow, background and line of a window that is over the editor, such as a dialog
    void DrawFloatingFrame(const Rect& window, Color background);

    // The same shadow around a window that drew itself, on the window being drawn
    void DrawOutsideShadow(const Rect& window);
}
