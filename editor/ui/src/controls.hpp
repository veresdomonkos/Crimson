#pragma once
#include <optional>
#include <string>
#include <string_view>

#include "crimson/editor/ui/types.hpp"

namespace crimson::editor::ui
{
    // Checkbox, also lit as if the pointer were on it, for a label beside it that clicks it
    bool CheckboxControl(std::string_view label, bool& value, bool lit);

    // The tick of a checked box, which the rect is
    void DrawTick(const Rect& box);

    // A button of a dialog, with the text in the color
    bool DialogButtonControl(std::string_view label, bool main, std::optional<Color> text);

    // A button of the project manager, which is higher than the others. The height and width are in pixels at 100% and on
    // screen, and a width of 0 fits the label.
    bool TallButton(std::string_view label, bool main, float height, float width);

    // A text field for a string of any length, as ImGui draws it, with a hint while it is empty
    bool StringField(const char* label, const char* hint, std::string& text);
}
