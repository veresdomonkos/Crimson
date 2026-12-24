#pragma once

#include <optional>

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_scancode.h>

#include "crimson/core/events.hpp"
#include "crimson/core/keys.hpp"

namespace crimson::sdl
{
    [[nodiscard]] SDL_Scancode ToScancode(KeyPosition position);

    // These give nothing for what the engine has no name for
    [[nodiscard]] std::optional<KeyPosition> ToKeyPosition(SDL_Scancode scancode);
    [[nodiscard]] std::optional<Key> ToKey(SDL_Keycode keycode);
    [[nodiscard]] std::optional<MouseButton> ToMouseButton(int button);
    [[nodiscard]] std::optional<GamepadButton> ToGamepadButton(SDL_GamepadButton button);

    [[nodiscard]] KeyModifiers ToModifiers(SDL_Keymod modifiers);
    [[nodiscard]] InputDevice ToInputDevice(SDL_GamepadType type);

    // Puts what SDL says of an axis, which can be a stick's or a trigger's, into the state
    void SetAxis(GamepadState& state, SDL_GamepadAxis axis, Sint16 value);
}
