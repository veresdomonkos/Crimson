#pragma once
#include <string>
#include <string_view>

#include <glm/vec2.hpp>

#include <crimson/core/keys.hpp>

#include "crimson/editor/ui/types.hpp"

namespace crimson::editor::ui
{
    // What the user is doing, as the UI sees it this frame
    namespace input
    {
        // Once for each press, and again while held if repeat is set
        [[nodiscard]] bool KeyPressed(Key key, bool repeat = false);

        [[nodiscard]] bool MouseClicked(MouseButton button);
        [[nodiscard]] bool MouseDoubleClicked(MouseButton button);
        [[nodiscard]] bool MouseDown(MouseButton button);
        [[nodiscard]] glm::vec2 MousePosition();
        [[nodiscard]] KeyModifiers Modifiers();

        // Any field, slider or drag is being used
        [[nodiscard]] bool IsEditingItem();

        // A text field has the keyboard
        [[nodiscard]] bool IsTyping();
        [[nodiscard]] bool IsAnyItemHovered();

        // Seconds since the UI started, and since the last frame
        [[nodiscard]] double Time();
        [[nodiscard]] float DeltaTime();

        void SetClipboard(std::string_view text);

        // Empty if there is none, or it isn't text
        [[nodiscard]] std::string GetClipboard();
    }

    // The item drawn last
    namespace item
    {
        [[nodiscard]] bool Hovered(bool whenDisabled = false);
        [[nodiscard]] bool Clicked(MouseButton button = MouseButton::Left);

        // The left button was pressed on it and is let go there, as a button is clicked. When it is disabled too, for a click
        // that only shows something.
        [[nodiscard]] bool PressedAndReleased(bool whenDisabled = false);

        // Hovered, with a double click of the left button
        [[nodiscard]] bool DoubleClicked();
        [[nodiscard]] bool Active();
        [[nodiscard]] bool Deactivated();
        [[nodiscard]] bool DeactivatedAfterEdit();

        // A tree node that was opened or closed by this click
        [[nodiscard]] bool ToggledOpen();

        // Some of it is on screen, which tells what is worth loading
        [[nodiscard]] bool Visible();
        [[nodiscard]] Rect Bounds();
    }
}
