#pragma once

#include <optional>

#include "crimson/core/keys.hpp"

namespace crimson::glfw
{
    // Nothing for a key the engine has no name for
    [[nodiscard]] std::optional<Key> ToKey(int glfwKey);

    // The key with the letter the layout in use has on this one: Z for the Y key of a Hungarian keyboard. Only for letters
    // from A to Z. The key itself where the layout has anything else.
    [[nodiscard]] Key ToLayoutKey(Key key, int glfwKey, int scancode);

    [[nodiscard]] std::optional<MouseButton> ToMouseButton(int glfwButton);

    [[nodiscard]] KeyModifiers ToModifiers(int glfwMods);
}
