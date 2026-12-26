#include "crimson/editor/panels/hierarchy_drop.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace crimson::editor::hierarchy_drop
{
    static int ParentOf(std::span<const Row> rows, int row)
    {
        for (int i = row - 1; i >= 0; --i)
        {
            if (rows[i].Depth < rows[row].Depth)
                return i;
        }

        return -1;
    }

    // The line above the row at the index, or below the last
    static std::optional<Target> AtLine(std::span<const Row> rows, int line, int wanted)
    {
        const int count = static_cast<int>(rows.size());
        if (line <= 0 || line > count)
            return std::nullopt;

        const Row& above = rows[line - 1];
        const Row* below = line < count ? &rows[line] : nullptr;

        // Inside what is dragged there is nowhere to put it
        if (above.Dragged && below && below->Dragged)
            return std::nullopt;

        // Above an open row's first child, the only place is before that child
        if (below && below->Depth > above.Depth)
        {
            if (!above.Holds || above.Dragged)
                return std::nullopt;

            return Target{ .Parent = line - 1, .Line = line, .Depth = below->Depth };
        }

        // Under a root that shows nothing
        if (above.Depth == 0)
            return above.Holds ? std::optional(Target{ .Parent = line - 1, .Line = line, .Depth = 1 }) : std::nullopt;

        // Otherwise it goes after the row above or after one of the rows that one is under, down to the level of the row
        // below. What is dragged can't go under itself, so its own level is the deepest there.
        std::optional<Target> best;

        for (int after = line - 1; after > 0; after = ParentOf(rows, after))
        {
            const int depth = rows[after].Depth;
            if (depth < (below ? below->Depth : 1))
                break;

            const int parent = ParentOf(rows, after);
            if (parent < 0 || !rows[parent].Holds || rows[parent].Dragged)
                continue;

            if (!best || std::abs(depth - wanted) < std::abs(best->Depth - wanted))
                best = Target{ .Parent = parent, .After = after, .Line = line, .Depth = depth };
        }

        return best;
    }

    std::optional<Target> Choose(std::span<const Row> rows, const Aim& aim, Hover& hover)
    {
        const int count = static_cast<int>(rows.size());
        if (count == 0 || aim.RowHeight <= 0.0f)
            return std::nullopt;

        const int row = std::max(0, static_cast<int>(std::floor(aim.Y / aim.RowHeight)));

        // Below the last row is the line under it
        if (row >= count)
        {
            hover = {};
            return aim.Between ? AtLine(rows, count, aim.Depth) : std::nullopt;
        }

        // On the row of what is dragged it stays where it is, until the mouse is moved sideways: to the right it goes into what
        // is above, and to the left out of the group it ends
        if (aim.Between && rows[row].Dragged && row > 0 && !rows[row - 1].Dragged)
        {
            int end = row + 1;
            while (end < count && rows[end].Dragged)
                ++end;

            hover = {};
            return AtLine(rows, aim.Depth < rows[row].Depth ? end : row, aim.Depth);
        }

        // What is under what is dragged has no middle: only the lines at its edges
        const bool takes = rows[row].Takes && !rows[row].Dragged;
        const float within = aim.Y - static_cast<float>(row) * aim.RowHeight;

        // Nothing goes beside the root, so all of its row is into it
        Zone zone = Zone::Into;

        if (row > 0 && aim.Between)
        {
            const float edge = takes || rows[row].Dragged ? aim.RowHeight / 3.0f : aim.RowHeight * 0.5f;

            if (within < edge)
                zone = Zone::Before;
            else if (within >= aim.RowHeight - edge)
                zone = Zone::After;

            if (hover.Row == row && hover.Zone != zone)
            {
                const float boundary = zone == Zone::Before || hover.Zone == Zone::Before ? edge : aim.RowHeight - edge;
                if (std::abs(within - boundary) < aim.Hold)
                    zone = hover.Zone;
            }
        }

        hover = { row, zone };

        if (zone == Zone::Into)
            return takes ? std::optional(Target{ .Into = true, .Parent = row, .Depth = rows[row].Depth + 1 }) : std::nullopt;

        return AtLine(rows, zone == Zone::Before ? row : row + 1, aim.Depth);
    }

    int LevelsMoved(float distance, float indent)
    {
        const int levels = static_cast<int>(std::floor(std::abs(distance) / indent + 0.35f));
        return distance < 0.0f ? -levels : levels;
    }
}
