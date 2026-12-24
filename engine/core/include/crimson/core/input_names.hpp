#pragma once
#include <array>
#include <string_view>

#include "crimson/core/enum_names.hpp"
#include "crimson/core/keys.hpp"

// What the keys and buttons are called, in files and where a player reads them

namespace crimson
{
    // The labels are those of a US layout, for keys that print nothing. What the others print, the window knows
    // (Window::GetKeyLabel).
    template <>
    struct EnumNames<KeyPosition>
    {
        static constexpr std::array Values = {
            EnumName{ "a", "A" }, EnumName{ "b", "B" }, EnumName{ "c", "C" }, EnumName{ "d", "D" },
            EnumName{ "e", "E" }, EnumName{ "f", "F" }, EnumName{ "g", "G" }, EnumName{ "h", "H" },
            EnumName{ "i", "I" }, EnumName{ "j", "J" }, EnumName{ "k", "K" }, EnumName{ "l", "L" },
            EnumName{ "m", "M" }, EnumName{ "n", "N" }, EnumName{ "o", "O" }, EnumName{ "p", "P" },
            EnumName{ "q", "Q" }, EnumName{ "r", "R" }, EnumName{ "s", "S" }, EnumName{ "t", "T" },
            EnumName{ "u", "U" }, EnumName{ "v", "V" }, EnumName{ "w", "W" }, EnumName{ "x", "X" },
            EnumName{ "y", "Y" }, EnumName{ "z", "Z" },

            EnumName{ "0", "0" }, EnumName{ "1", "1" }, EnumName{ "2", "2" }, EnumName{ "3", "3" },
            EnumName{ "4", "4" }, EnumName{ "5", "5" }, EnumName{ "6", "6" }, EnumName{ "7", "7" },
            EnumName{ "8", "8" }, EnumName{ "9", "9" },

            EnumName{ "f1", "F1" }, EnumName{ "f2", "F2" }, EnumName{ "f3", "F3" }, EnumName{ "f4", "F4" },
            EnumName{ "f5", "F5" }, EnumName{ "f6", "F6" }, EnumName{ "f7", "F7" }, EnumName{ "f8", "F8" },
            EnumName{ "f9", "F9" }, EnumName{ "f10", "F10" }, EnumName{ "f11", "F11" }, EnumName{ "f12", "F12" },
            EnumName{ "f13", "F13" }, EnumName{ "f14", "F14" }, EnumName{ "f15", "F15" }, EnumName{ "f16", "F16" },
            EnumName{ "f17", "F17" }, EnumName{ "f18", "F18" }, EnumName{ "f19", "F19" }, EnumName{ "f20", "F20" },
            EnumName{ "f21", "F21" }, EnumName{ "f22", "F22" }, EnumName{ "f23", "F23" }, EnumName{ "f24", "F24" },

            EnumName{ "space", "Space" }, EnumName{ "apostrophe", "'" }, EnumName{ "comma", "," },
            EnumName{ "minus", "-" }, EnumName{ "period", "." }, EnumName{ "slash", "/" }, EnumName{ "semicolon", ";" },
            EnumName{ "equal", "=" }, EnumName{ "leftBracket", "[" }, EnumName{ "backslash", "\\" },
            EnumName{ "rightBracket", "]" }, EnumName{ "graveAccent", "`" },
            EnumName{ "intlBackslash", "Intl \\" }, EnumName{ "intlRo", "Intl Ro" }, EnumName{ "intlYen", "Intl Yen" },

            EnumName{ "escape", "Esc" }, EnumName{ "enter", "Enter" }, EnumName{ "tab", "Tab" },
            EnumName{ "backspace", "Backspace" }, EnumName{ "insert", "Insert" }, EnumName{ "delete", "Delete" },

            EnumName{ "right", "Right Arrow" }, EnumName{ "left", "Left Arrow" }, EnumName{ "down", "Down Arrow" },
            EnumName{ "up", "Up Arrow" }, EnumName{ "pageUp", "Page Up" }, EnumName{ "pageDown", "Page Down" },
            EnumName{ "home", "Home" }, EnumName{ "end", "End" },

            EnumName{ "capsLock", "Caps Lock" }, EnumName{ "scrollLock", "Scroll Lock" },
            EnumName{ "numLock", "Num Lock" }, EnumName{ "printScreen", "Print Screen" }, EnumName{ "pause", "Pause" },

            EnumName{ "keypad0", "Keypad 0" }, EnumName{ "keypad1", "Keypad 1" }, EnumName{ "keypad2", "Keypad 2" },
            EnumName{ "keypad3", "Keypad 3" }, EnumName{ "keypad4", "Keypad 4" }, EnumName{ "keypad5", "Keypad 5" },
            EnumName{ "keypad6", "Keypad 6" }, EnumName{ "keypad7", "Keypad 7" }, EnumName{ "keypad8", "Keypad 8" },
            EnumName{ "keypad9", "Keypad 9" }, EnumName{ "keypadDecimal", "Keypad ." },
            EnumName{ "keypadDivide", "Keypad /" }, EnumName{ "keypadMultiply", "Keypad *" },
            EnumName{ "keypadSubtract", "Keypad -" }, EnumName{ "keypadAdd", "Keypad +" },
            EnumName{ "keypadEnter", "Keypad Enter" }, EnumName{ "keypadEqual", "Keypad =" },
            EnumName{ "keypadComma", "Keypad ," },

            EnumName{ "leftShift", "Left Shift" }, EnumName{ "leftControl", "Left Ctrl" },
            EnumName{ "leftAlt", "Left Alt" }, EnumName{ "leftSuper", "Left Super" },
            EnumName{ "rightShift", "Right Shift" }, EnumName{ "rightControl", "Right Ctrl" },
            EnumName{ "rightAlt", "Right Alt" }, EnumName{ "rightSuper", "Right Super" }, EnumName{ "menu", "Menu" }
        };
    };

    template <>
    struct EnumNames<MouseButton>
    {
        static constexpr std::array Values = {
            EnumName{ "left", "Left Mouse Button" }, EnumName{ "right", "Right Mouse Button" },
            EnumName{ "middle", "Middle Mouse Button" }, EnumName{ "back", "Mouse Button 4" },
            EnumName{ "forward", "Mouse Button 5" }
        };
    };

    // The labels are those of an Xbox controller
    template <>
    struct EnumNames<GamepadButton>
    {
        static constexpr std::array Values = {
            EnumName{ "south", "A" }, EnumName{ "east", "B" }, EnumName{ "west", "X" }, EnumName{ "north", "Y" },
            EnumName{ "leftShoulder", "LB" }, EnumName{ "rightShoulder", "RB" }, EnumName{ "leftTrigger", "LT" },
            EnumName{ "rightTrigger", "RT" }, EnumName{ "leftStickPress", "Left Stick Press" },
            EnumName{ "rightStickPress", "Right Stick Press" }, EnumName{ "back", "View" }, EnumName{ "start", "Menu" },
            EnumName{ "dpadUp", "D-Pad Up" }, EnumName{ "dpadDown", "D-Pad Down" },
            EnumName{ "dpadLeft", "D-Pad Left" }, EnumName{ "dpadRight", "D-Pad Right" }
        };
    };

    template <>
    struct EnumNames<GamepadStick>
    {
        static constexpr std::array Values = { EnumName{ "leftStick", "Left Stick" }, EnumName{ "rightStick", "Right Stick" } };
    };

    static_assert(EnumNames<KeyPosition>::Values.size() == kKeyPositionCount, "Every KeyPosition has a name");
    static_assert(EnumNames<MouseButton>::Values.size() == kMouseButtonCount, "Every MouseButton has a name");
    static_assert(EnumNames<GamepadButton>::Values.size() == kGamepadButtonCount, "Every GamepadButton has a name");
    static_assert(EnumNames<GamepadStick>::Values.size() == kGamepadStickCount, "Every GamepadStick has a name");

    // What a shortcut's key is called, in the order of Key
    inline constexpr std::array<std::string_view, kKeyCount> kKeyLabels = {
        "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P", "Q", "R", "S", "T", "U", "V",
        "W", "X", "Y", "Z",
        "0", "1", "2", "3", "4", "5", "6", "7", "8", "9",
        "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12", "F13", "F14", "F15", "F16", "F17",
        "F18", "F19", "F20", "F21", "F22", "F23", "F24",
        "Space", "'", ",", "-", ".", "/", ";", "=", "[", "\\", "]", "`", "Esc", "Enter", "Tab", "Backspace", "Insert",
        "Delete", "Right Arrow", "Left Arrow", "Down Arrow", "Up Arrow", "Page Up", "Page Down", "Home", "End",
        "Caps Lock", "Scroll Lock", "Num Lock", "Print Screen", "Pause", "Left Shift", "Left Ctrl", "Left Alt",
        "Left Super", "Right Shift", "Right Ctrl", "Right Alt", "Right Super", "Menu"
    };

    static_assert(!kKeyLabels.back().empty(), "Every Key has a label");

    // What a PlayStation controller has on the same buttons, in the order of GamepadButton
    inline constexpr std::array<std::string_view, kGamepadButtonCount> kPlayStationLabels = {
        "Cross", "Circle", "Square", "Triangle", "L1", "R1", "L2", "R2", "L3", "R3", "Share", "Options",
        "D-Pad Up", "D-Pad Down", "D-Pad Left", "D-Pad Right"
    };

    static_assert(!kPlayStationLabels.back().empty(), "Every GamepadButton has a PlayStation label");
}
