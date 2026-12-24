#include "crimson/editor/ui/commands.hpp"

#include <cstddef>

#include <crimson/core/input_names.hpp>

namespace crimson::editor::ui
{
    std::string ToText(const Shortcut& shortcut)
    {
        std::string text;

        if (HasModifier(shortcut.Modifiers, KeyModifiers::Control))
            text += "Ctrl+";
        if (HasModifier(shortcut.Modifiers, KeyModifiers::Alt))
            text += "Alt+";
        if (HasModifier(shortcut.Modifiers, KeyModifiers::Shift))
            text += "Shift+";
        if (HasModifier(shortcut.Modifiers, KeyModifiers::Super))
            text += "Super+";

        return text + std::string(EnumNames<Key>::Values[static_cast<std::size_t>(shortcut.Key)].Label);
    }
}
