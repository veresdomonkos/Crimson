#pragma once

#include <array>
#include <bitset>
#include <optional>

#include <glm/vec2.hpp>

#include "crimson/core/events.hpp"
#include "crimson/core/keys.hpp"

namespace crimson
{
    // The state of the keyboard, the mouse and the gamepads for a window, kept up to date from the events the window sends
    class WindowInput
    {
    public:
        // Give it every event the window sends
        void OnEvent(WindowEvent& event);

        // Call once a frame, after the window sent its events
        void Update();

        [[nodiscard]] bool IsKeyDown(KeyPosition key) const;
        [[nodiscard]] bool IsMouseButtonDown(MouseButton button) const;

        // Whether it went down since the last Update, also if it is up again. A key that repeats while it is held doesn't.
        [[nodiscard]] bool WasPressed(KeyPosition key) const;
        [[nodiscard]] bool WasPressed(MouseButton button) const;
        [[nodiscard]] bool WasPressed(GamepadButton button) const;

        // All gamepads count as one: a button that is down on any of them, and the trigger or stick that is pushed the furthest
        [[nodiscard]] bool IsGamepadButtonDown(GamepadButton button) const;
        [[nodiscard]] float GetPressure(GamepadButton button) const; // 0 to 1, between them only for a trigger

        // No longer than 1, right and up are positive. Nothing for one that is barely off its middle, as a stick that is let go
        // rarely rests exactly there.
        [[nodiscard]] glm::vec2 GetStick(GamepadStick stick) const;

        // The device that was used last since the last Update, or none if none was
        [[nodiscard]] std::optional<InputDevice> GetUsedDevice() const { return m_last.Device; }

        // In window coordinates, where the last mouse move event put it
        [[nodiscard]] glm::vec2 GetMousePosition() const { return m_mousePosition; }

        // A copy whose mouse position is measured from the corner, for what has only a part of the window
        [[nodiscard]] WindowInput SeenFrom(glm::vec2 corner) const
        {
            WindowInput seen = *this;
            seen.m_mousePosition -= corner;
            return seen;
        }

        // How far the mouse moved since the last Update, in pixels
        [[nodiscard]] glm::vec2 GetMouseDelta() const { return m_last.MouseDelta; }

        // How far the wheel turned since the last Update, in notches. Up, away from the user, is a positive y.
        [[nodiscard]] glm::vec2 GetScrollDelta() const { return m_last.ScrollDelta; }
    private:
        void OnGamepad(const GamepadEvent& event);
    private:
        std::bitset<kKeyPositionCount> m_keys;
        std::bitset<kMouseButtonCount> m_buttons;

        std::array<GamepadState, kGamepadCount> m_gamepads;

        glm::vec2 m_mousePosition{0.0f};

        // What the events between two Updates add up to
        struct Happened
        {
            glm::vec2 MouseDelta{0.0f};
            glm::vec2 ScrollDelta{0.0f};
            std::bitset<kKeyPositionCount> Keys; // that went down, as the ones below
            std::bitset<kMouseButtonCount> Buttons;
            std::bitset<kGamepadButtonCount> GamepadButtons;
            std::optional<InputDevice> Device;
        };

        Happened m_last;    // before the last Update
        Happened m_pending; // since then
    };
}
