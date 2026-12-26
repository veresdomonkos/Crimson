#pragma once
#include <string_view>

#include "crimson/editor/ui/types.hpp"

namespace crimson::editor::ui
{
    // Where the two panes of a split go
    struct SplitPanes
    {
        Rect First;
        Rect Second;
    };

    // Two panes side by side with a line between them, which is dragged to size the first. Where the area is too narrow for
    // the least of both, the first is above the second, with its share of the height. The sizes are in pixels at 100%.
    [[nodiscard]] SplitPanes Split(std::string_view id, const Rect& area, float& firstWidth, float leastFirst, float leastSecond,
                                   float stackedShare = 0.4f);
}
