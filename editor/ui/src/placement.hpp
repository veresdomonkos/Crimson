#pragma once

namespace crimson::editor::ui
{
    // Called before every item of the layer is drawn, to put it on the line of its row, if it has one. A row only
    // places the items of the window it was started in, so a tooltip or a popup drawn in the middle of it stays where it is.
    void PlaceItem();

    // How tall the controls of the toolbar are that is being drawn into the current window, or zero where none is
    [[nodiscard]] float ToolbarLineHeight();
}
