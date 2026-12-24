#include "sdl_input.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <iterator>

#include <SDL3/SDL_mouse.h>

namespace crimson::sdl
{
    namespace
    {
        struct PositionMapping
        {
            SDL_Scancode Scancode;
            KeyPosition Position;
        };

        // Every KeyPosition once, which the static_asserts below check. SDL's numbers have gaps, and ours index arrays.
        constexpr PositionMapping kPositions[] =
        {
            { SDL_SCANCODE_A, KeyPosition::A }, { SDL_SCANCODE_B, KeyPosition::B }, { SDL_SCANCODE_C, KeyPosition::C },
            { SDL_SCANCODE_D, KeyPosition::D }, { SDL_SCANCODE_E, KeyPosition::E }, { SDL_SCANCODE_F, KeyPosition::F },
            { SDL_SCANCODE_G, KeyPosition::G }, { SDL_SCANCODE_H, KeyPosition::H }, { SDL_SCANCODE_I, KeyPosition::I },
            { SDL_SCANCODE_J, KeyPosition::J }, { SDL_SCANCODE_K, KeyPosition::K }, { SDL_SCANCODE_L, KeyPosition::L },
            { SDL_SCANCODE_M, KeyPosition::M }, { SDL_SCANCODE_N, KeyPosition::N }, { SDL_SCANCODE_O, KeyPosition::O },
            { SDL_SCANCODE_P, KeyPosition::P }, { SDL_SCANCODE_Q, KeyPosition::Q }, { SDL_SCANCODE_R, KeyPosition::R },
            { SDL_SCANCODE_S, KeyPosition::S }, { SDL_SCANCODE_T, KeyPosition::T }, { SDL_SCANCODE_U, KeyPosition::U },
            { SDL_SCANCODE_V, KeyPosition::V }, { SDL_SCANCODE_W, KeyPosition::W }, { SDL_SCANCODE_X, KeyPosition::X },
            { SDL_SCANCODE_Y, KeyPosition::Y }, { SDL_SCANCODE_Z, KeyPosition::Z },

            { SDL_SCANCODE_0, KeyPosition::D0 }, { SDL_SCANCODE_1, KeyPosition::D1 }, { SDL_SCANCODE_2, KeyPosition::D2 },
            { SDL_SCANCODE_3, KeyPosition::D3 }, { SDL_SCANCODE_4, KeyPosition::D4 }, { SDL_SCANCODE_5, KeyPosition::D5 },
            { SDL_SCANCODE_6, KeyPosition::D6 }, { SDL_SCANCODE_7, KeyPosition::D7 }, { SDL_SCANCODE_8, KeyPosition::D8 },
            { SDL_SCANCODE_9, KeyPosition::D9 },

            { SDL_SCANCODE_F1, KeyPosition::F1 }, { SDL_SCANCODE_F2, KeyPosition::F2 }, { SDL_SCANCODE_F3, KeyPosition::F3 },
            { SDL_SCANCODE_F4, KeyPosition::F4 }, { SDL_SCANCODE_F5, KeyPosition::F5 }, { SDL_SCANCODE_F6, KeyPosition::F6 },
            { SDL_SCANCODE_F7, KeyPosition::F7 }, { SDL_SCANCODE_F8, KeyPosition::F8 }, { SDL_SCANCODE_F9, KeyPosition::F9 },
            { SDL_SCANCODE_F10, KeyPosition::F10 }, { SDL_SCANCODE_F11, KeyPosition::F11 }, { SDL_SCANCODE_F12, KeyPosition::F12 },
            { SDL_SCANCODE_F13, KeyPosition::F13 }, { SDL_SCANCODE_F14, KeyPosition::F14 }, { SDL_SCANCODE_F15, KeyPosition::F15 },
            { SDL_SCANCODE_F16, KeyPosition::F16 }, { SDL_SCANCODE_F17, KeyPosition::F17 }, { SDL_SCANCODE_F18, KeyPosition::F18 },
            { SDL_SCANCODE_F19, KeyPosition::F19 }, { SDL_SCANCODE_F20, KeyPosition::F20 }, { SDL_SCANCODE_F21, KeyPosition::F21 },
            { SDL_SCANCODE_F22, KeyPosition::F22 }, { SDL_SCANCODE_F23, KeyPosition::F23 }, { SDL_SCANCODE_F24, KeyPosition::F24 },

            { SDL_SCANCODE_SPACE, KeyPosition::Space }, { SDL_SCANCODE_APOSTROPHE, KeyPosition::Apostrophe },
            { SDL_SCANCODE_COMMA, KeyPosition::Comma }, { SDL_SCANCODE_MINUS, KeyPosition::Minus },
            { SDL_SCANCODE_PERIOD, KeyPosition::Period }, { SDL_SCANCODE_SLASH, KeyPosition::Slash },
            { SDL_SCANCODE_SEMICOLON, KeyPosition::Semicolon }, { SDL_SCANCODE_EQUALS, KeyPosition::Equal },
            { SDL_SCANCODE_LEFTBRACKET, KeyPosition::LeftBracket }, { SDL_SCANCODE_BACKSLASH, KeyPosition::Backslash },
            { SDL_SCANCODE_RIGHTBRACKET, KeyPosition::RightBracket }, { SDL_SCANCODE_GRAVE, KeyPosition::GraveAccent },
            { SDL_SCANCODE_NONUSBACKSLASH, KeyPosition::IntlBackslash }, { SDL_SCANCODE_INTERNATIONAL1, KeyPosition::IntlRo },
            { SDL_SCANCODE_INTERNATIONAL3, KeyPosition::IntlYen },

            { SDL_SCANCODE_ESCAPE, KeyPosition::Escape }, { SDL_SCANCODE_RETURN, KeyPosition::Enter }, { SDL_SCANCODE_TAB, KeyPosition::Tab },
            { SDL_SCANCODE_BACKSPACE, KeyPosition::Backspace }, { SDL_SCANCODE_INSERT, KeyPosition::Insert }, { SDL_SCANCODE_DELETE, KeyPosition::Delete },
            { SDL_SCANCODE_RIGHT, KeyPosition::Right }, { SDL_SCANCODE_LEFT, KeyPosition::Left }, { SDL_SCANCODE_DOWN, KeyPosition::Down },
            { SDL_SCANCODE_UP, KeyPosition::Up }, { SDL_SCANCODE_PAGEUP, KeyPosition::PageUp }, { SDL_SCANCODE_PAGEDOWN, KeyPosition::PageDown },
            { SDL_SCANCODE_HOME, KeyPosition::Home }, { SDL_SCANCODE_END, KeyPosition::End }, { SDL_SCANCODE_CAPSLOCK, KeyPosition::CapsLock },
            { SDL_SCANCODE_SCROLLLOCK, KeyPosition::ScrollLock }, { SDL_SCANCODE_NUMLOCKCLEAR, KeyPosition::NumLock },
            { SDL_SCANCODE_PRINTSCREEN, KeyPosition::PrintScreen }, { SDL_SCANCODE_PAUSE, KeyPosition::Pause },

            { SDL_SCANCODE_KP_0, KeyPosition::Keypad0 }, { SDL_SCANCODE_KP_1, KeyPosition::Keypad1 },
            { SDL_SCANCODE_KP_2, KeyPosition::Keypad2 }, { SDL_SCANCODE_KP_3, KeyPosition::Keypad3 },
            { SDL_SCANCODE_KP_4, KeyPosition::Keypad4 }, { SDL_SCANCODE_KP_5, KeyPosition::Keypad5 },
            { SDL_SCANCODE_KP_6, KeyPosition::Keypad6 }, { SDL_SCANCODE_KP_7, KeyPosition::Keypad7 },
            { SDL_SCANCODE_KP_8, KeyPosition::Keypad8 }, { SDL_SCANCODE_KP_9, KeyPosition::Keypad9 },
            { SDL_SCANCODE_KP_PERIOD, KeyPosition::KeypadDecimal }, { SDL_SCANCODE_KP_DIVIDE, KeyPosition::KeypadDivide },
            { SDL_SCANCODE_KP_MULTIPLY, KeyPosition::KeypadMultiply }, { SDL_SCANCODE_KP_MINUS, KeyPosition::KeypadSubtract },
            { SDL_SCANCODE_KP_PLUS, KeyPosition::KeypadAdd }, { SDL_SCANCODE_KP_ENTER, KeyPosition::KeypadEnter },
            { SDL_SCANCODE_KP_EQUALS, KeyPosition::KeypadEqual }, { SDL_SCANCODE_KP_COMMA, KeyPosition::KeypadComma },

            { SDL_SCANCODE_LSHIFT, KeyPosition::LeftShift }, { SDL_SCANCODE_LCTRL, KeyPosition::LeftControl },
            { SDL_SCANCODE_LALT, KeyPosition::LeftAlt }, { SDL_SCANCODE_LGUI, KeyPosition::LeftSuper },
            { SDL_SCANCODE_RSHIFT, KeyPosition::RightShift }, { SDL_SCANCODE_RCTRL, KeyPosition::RightControl },
            { SDL_SCANCODE_RALT, KeyPosition::RightAlt }, { SDL_SCANCODE_RGUI, KeyPosition::RightSuper },
            { SDL_SCANCODE_APPLICATION, KeyPosition::Menu },
        };

        // The keys that follow each other in both SDL's numbers and ours, starting with these
        struct KeyRun
        {
            SDL_Keycode First;
            Key FirstKey;
            std::size_t Count = 1;
        };

        constexpr KeyRun kKeys[] =
        {
            { SDLK_A, Key::A, 26 }, { SDLK_0, Key::D0, 10 }, { SDLK_F1, Key::F1, 12 }, { SDLK_F13, Key::F13, 12 },

            { SDLK_SPACE, Key::Space }, { SDLK_APOSTROPHE, Key::Apostrophe }, { SDLK_COMMA, Key::Comma },
            { SDLK_MINUS, Key::Minus }, { SDLK_PERIOD, Key::Period }, { SDLK_SLASH, Key::Slash },
            { SDLK_SEMICOLON, Key::Semicolon }, { SDLK_EQUALS, Key::Equal }, { SDLK_LEFTBRACKET, Key::LeftBracket },
            { SDLK_BACKSLASH, Key::Backslash }, { SDLK_RIGHTBRACKET, Key::RightBracket }, { SDLK_GRAVE, Key::GraveAccent },

            { SDLK_ESCAPE, Key::Escape }, { SDLK_RETURN, Key::Enter }, { SDLK_TAB, Key::Tab },
            { SDLK_BACKSPACE, Key::Backspace }, { SDLK_INSERT, Key::Insert }, { SDLK_DELETE, Key::Delete },
            { SDLK_RIGHT, Key::Right }, { SDLK_LEFT, Key::Left }, { SDLK_DOWN, Key::Down }, { SDLK_UP, Key::Up },
            { SDLK_PAGEUP, Key::PageUp }, { SDLK_PAGEDOWN, Key::PageDown }, { SDLK_HOME, Key::Home }, { SDLK_END, Key::End },
            { SDLK_CAPSLOCK, Key::CapsLock }, { SDLK_SCROLLLOCK, Key::ScrollLock }, { SDLK_NUMLOCKCLEAR, Key::NumLock },
            { SDLK_PRINTSCREEN, Key::PrintScreen }, { SDLK_PAUSE, Key::Pause },

            { SDLK_LSHIFT, Key::LeftShift }, { SDLK_LCTRL, Key::LeftControl }, { SDLK_LALT, Key::LeftAlt }, { SDLK_LGUI, Key::LeftSuper },
            { SDLK_RSHIFT, Key::RightShift }, { SDLK_RCTRL, Key::RightControl }, { SDLK_RALT, Key::RightAlt }, { SDLK_RGUI, Key::RightSuper },
            { SDLK_MODE, Key::RightAlt }, // AltGr
            { SDLK_APPLICATION, Key::Menu },
        };

        constexpr bool EveryPositionIsThereOnce()
        {
            for (std::size_t index = 0; index < kKeyPositionCount; ++index)
            {
                if (std::ranges::count(kPositions, static_cast<KeyPosition>(index), &PositionMapping::Position) != 1)
                    return false;
            }

            return true;
        }

        // ToKeyPosition takes the first match, so a scancode that two positions share leaves the second one unreachable
        constexpr bool EveryScancodeIsThereOnce()
        {
            return std::ranges::all_of(kPositions, [](const PositionMapping& mapping)
            {
                return std::ranges::count(kPositions, mapping.Scancode, &PositionMapping::Scancode) == 1;
            });
        }

        constexpr bool EveryKeyIsThere()
        {
            std::array<bool, kKeyCount> found{};
            for (const KeyRun& run : kKeys)
            {
                for (std::size_t index = 0; index < run.Count; ++index)
                    found[static_cast<std::size_t>(run.FirstKey) + index] = true;
            }

            return std::ranges::all_of(found, std::identity{});
        }

        static_assert(std::size(kPositions) == kKeyPositionCount && EveryPositionIsThereOnce(), "Every KeyPosition has one scancode");
        static_assert(EveryScancodeIsThereOnce(), "Every scancode has at most one KeyPosition");
        static_assert(EveryKeyIsThere(), "Every Key has a keycode");

        // -1 to 1, as SDL's numbers go one further down than up
        float ToUnit(Sint16 value)
        {
            return std::max(static_cast<float>(value) / static_cast<float>(SDL_JOYSTICK_AXIS_MAX), -1.0f);
        }
    }

    SDL_Scancode ToScancode(KeyPosition position)
    {
        return std::ranges::find(kPositions, position, &PositionMapping::Position)->Scancode;
    }

    std::optional<KeyPosition> ToKeyPosition(SDL_Scancode scancode)
    {
        const auto found = std::ranges::find(kPositions, scancode, &PositionMapping::Scancode);
        return found != std::end(kPositions) ? std::optional(found->Position) : std::nullopt;
    }

    std::optional<Key> ToKey(SDL_Keycode keycode)
    {
        for (const KeyRun& run : kKeys)
        {
            if (keycode >= run.First && keycode - run.First < run.Count)
                return static_cast<Key>(static_cast<std::size_t>(run.FirstKey) + (keycode - run.First));
        }

        return std::nullopt;
    }

    std::optional<MouseButton> ToMouseButton(int button)
    {
        switch (button)
        {
            case SDL_BUTTON_LEFT:   return MouseButton::Left;
            case SDL_BUTTON_RIGHT:  return MouseButton::Right;
            case SDL_BUTTON_MIDDLE: return MouseButton::Middle;
            case SDL_BUTTON_X1:     return MouseButton::Back;
            case SDL_BUTTON_X2:     return MouseButton::Forward;
            default:                return std::nullopt;
        }
    }

    std::optional<GamepadButton> ToGamepadButton(SDL_GamepadButton button)
    {
        switch (button)
        {
            case SDL_GAMEPAD_BUTTON_SOUTH:          return GamepadButton::South;
            case SDL_GAMEPAD_BUTTON_EAST:           return GamepadButton::East;
            case SDL_GAMEPAD_BUTTON_WEST:           return GamepadButton::West;
            case SDL_GAMEPAD_BUTTON_NORTH:          return GamepadButton::North;
            case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:  return GamepadButton::LeftShoulder;
            case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return GamepadButton::RightShoulder;
            case SDL_GAMEPAD_BUTTON_LEFT_STICK:     return GamepadButton::LeftStickPress;
            case SDL_GAMEPAD_BUTTON_RIGHT_STICK:    return GamepadButton::RightStickPress;
            case SDL_GAMEPAD_BUTTON_BACK:           return GamepadButton::Back;
            case SDL_GAMEPAD_BUTTON_START:          return GamepadButton::Start;
            case SDL_GAMEPAD_BUTTON_DPAD_UP:        return GamepadButton::DPadUp;
            case SDL_GAMEPAD_BUTTON_DPAD_DOWN:      return GamepadButton::DPadDown;
            case SDL_GAMEPAD_BUTTON_DPAD_LEFT:      return GamepadButton::DPadLeft;
            case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:     return GamepadButton::DPadRight;
            default:                                return std::nullopt;
        }
    }

    KeyModifiers ToModifiers(SDL_Keymod held)
    {
        KeyModifiers modifiers = KeyModifiers::None;

        if (held & SDL_KMOD_SHIFT) modifiers = modifiers | KeyModifiers::Shift;
        if (held & SDL_KMOD_CTRL)  modifiers = modifiers | KeyModifiers::Control;
        if (held & SDL_KMOD_GUI)   modifiers = modifiers | KeyModifiers::Super;

        // AltGr is an Alt as well
        if (held & (SDL_KMOD_ALT | SDL_KMOD_MODE)) modifiers = modifiers | KeyModifiers::Alt;

        return modifiers;
    }

    InputDevice ToInputDevice(SDL_GamepadType type)
    {
        switch (type)
        {
            case SDL_GAMEPAD_TYPE_PS3:
            case SDL_GAMEPAD_TYPE_PS4:
            case SDL_GAMEPAD_TYPE_PS5:
                return InputDevice::PlayStation;
            default:
                return InputDevice::Xbox;
        }
    }

    void SetAxis(GamepadState& state, SDL_GamepadAxis axis, Sint16 value)
    {
        glm::vec2& left = state.Sticks[static_cast<std::size_t>(GamepadStick::Left)];
        glm::vec2& right = state.Sticks[static_cast<std::size_t>(GamepadStick::Right)];

        // SDL has down as positive
        switch (axis)
        {
            case SDL_GAMEPAD_AXIS_LEFTX:         left.x = ToUnit(value); break;
            case SDL_GAMEPAD_AXIS_LEFTY:         left.y = -ToUnit(value); break;
            case SDL_GAMEPAD_AXIS_RIGHTX:        right.x = ToUnit(value); break;
            case SDL_GAMEPAD_AXIS_RIGHTY:        right.y = -ToUnit(value); break;
            case SDL_GAMEPAD_AXIS_LEFT_TRIGGER:  state.LeftTrigger = ToUnit(value); break;
            case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER: state.RightTrigger = ToUnit(value); break;
            default:                             break;
        }
    }
}
