#pragma once
#include <string>
#include <string_view>

namespace crimson::editor::ui
{
    // Checkbox, also lit as if the pointer were on it, for a label beside it that clicks it
    bool CheckboxControl(std::string_view label, bool& value, bool lit);

    // A text field for a string of any length, as ImGui draws it, with a hint while it is empty
    bool StringField(const char* label, const char* hint, std::string& text);
}
