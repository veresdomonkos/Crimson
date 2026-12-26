#pragma once
#include <string_view>

namespace crimson::editor::ui
{
    // Checkbox, also lit as if the pointer were on it, for a label beside it that clicks it
    bool CheckboxControl(std::string_view label, bool& value, bool lit);
}
