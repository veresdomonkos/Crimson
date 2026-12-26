#pragma once

// Parts of the UI layer on their own, without a project, so each is seen as it is. Each draws a window for a frame.
namespace crimson::pictures::gallery
{
    // The type scale, the text colors and the plain controls
    void DrawText();

    // Rows of lists and trees, and tiles, in the states that don't need the pointer
    void DrawRows();

    // Buttons, tools, check boxes and fields, in the states that don't need the pointer
    void DrawControls();

    // The Inspector's rows: numbers that fit and that don't, a slider, a color and references, and the same switched off
    void DrawFields();

    // Lists whose entries are added, removed and moved, one of them empty, among other rows
    void DrawLists();
}
