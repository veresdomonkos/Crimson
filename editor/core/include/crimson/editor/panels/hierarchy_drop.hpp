#pragma once
#include <optional>
#include <span>

// Where what is dragged over the Hierarchy goes, from the rows as they are shown and the mouse's place among them
namespace crimson::editor::hierarchy_drop
{
    // A shown row, in the order they are shown, the root first
    struct Row
    {
        int Depth = 0;
        bool Holds = true; // something can be put under it
        bool Takes = true; // and what is dragged can be dropped onto it
        bool Dragged = false; // it is what is dragged, or is under it
    };

    // The third of a row at each edge puts what is dragged between it and its neighbor, or half of a row that takes nothing
    enum class Zone
    {
        Before,
        Into,
        After
    };

    // The row and the zone of it the mouse was in, which it stays in until it is well past the edge of the zone
    struct Hover
    {
        int Row = -1;
        hierarchy_drop::Zone Zone = hierarchy_drop::Zone::Into;
    };

    struct Aim
    {
        float Y = 0.0f; // of the mouse, from the top of the first row
        float RowHeight = 24.0f;
        float Hold = 3.0f;

        // The level wanted where a line allows more than one
        int Depth = 1;

        // False for what can only be dropped onto a row
        bool Between = true;
    };

    struct Target
    {
        bool Into = false; // last under the parent, and otherwise where the line is
        int Parent = 0; // a row
        int After = -1; // the row it goes right after, or -1 for first under the parent
        int Line = 0; // the line is above this row
        int Depth = 0; // of the line
    };

    // Nothing where what is dragged can't go. The hover is the frame before's, and becomes this one's.
    [[nodiscard]] std::optional<Target> Choose(std::span<const Row> rows, const Aim& aim, Hover& hover);

    // How many levels an entity is moved by dragging it sideways from where it was grabbed, one for each indent, from about
    // two thirds of one on
    [[nodiscard]] int LevelsMoved(float distance, float indent);
}
