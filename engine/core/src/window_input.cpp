#include "crimson/core/window_input.hpp"

#include <algorithm>
#include <utility>

#include <glm/geometric.hpp>

namespace crimson
{
    // How far from its middle a stick, or from its rest a trigger, still counts as let go
    constexpr float kDeadZone = 0.15f;

    // Starts at 0 where the dead zone ends, so that all values from 0 to 1 are there
    static float WithoutDeadZone(float pushed)
    {
        return std::clamp((pushed - kDeadZone) / (1.0f - kDeadZone), 0.0f, 1.0f);
    }

    // Round, so that a stick isn't drawn to the axes
    static glm::vec2 WithoutDeadZone(glm::vec2 stick)
    {
        const float length = glm::length(stick);
        return length > kDeadZone ? stick / length * WithoutDeadZone(length) : glm::vec2(0.0f);
    }

    static bool IsPushed(const GamepadState& state)
    {
        return std::ranges::any_of(state.Sticks, [](glm::vec2 stick) { return glm::length(stick) > kDeadZone; })
            || std::max(state.LeftTrigger, state.RightTrigger) > kDeadZone;
    }

    // Nothing here marks an event handled, as whatever else wants it should still see it
    void WindowInput::OnEvent(WindowEvent& event)
    {
        EventDispatcher dispatcher(event);

        dispatcher.Dispatch<KeyPressEvent>([this](KeyPressEvent& press)
        {
            const auto key = static_cast<std::size_t>(press.GetPosition());
            m_keys.set(key);

            if (!press.IsRepeat())
            {
                m_pending.Keys.set(key);
                m_pending.Device = InputDevice::KeyboardMouse;
            }

            return false;
        });

        dispatcher.Dispatch<KeyReleaseEvent>([this](KeyReleaseEvent& release)
        {
            m_keys.reset(static_cast<std::size_t>(release.GetPosition()));
            return false;
        });

        dispatcher.Dispatch<MouseButtonPressEvent>([this](MouseButtonPressEvent& press)
        {
            const auto button = static_cast<std::size_t>(press.GetButton());
            m_buttons.set(button);
            m_pending.Buttons.set(button);
            m_pending.Device = InputDevice::KeyboardMouse;
            return false;
        });

        dispatcher.Dispatch<MouseButtonReleaseEvent>([this](MouseButtonReleaseEvent& release)
        {
            m_buttons.reset(static_cast<std::size_t>(release.GetButton()));
            return false;
        });

        dispatcher.Dispatch<MouseMoveEvent>([this](MouseMoveEvent& move)
        {
            m_mousePosition = move.GetPosition();
            m_pending.MouseDelta += move.GetDelta();

            // One that only says where it is
            if (move.GetDelta() != glm::vec2(0.0f))
                m_pending.Device = InputDevice::KeyboardMouse;

            return false;
        });

        dispatcher.Dispatch<MouseScrollEvent>([this](MouseScrollEvent& scroll)
        {
            m_pending.ScrollDelta += scroll.GetOffset();
            m_pending.Device = InputDevice::KeyboardMouse;
            return false;
        });

        dispatcher.Dispatch<GamepadEvent>([this](GamepadEvent& gamepad)
        {
            OnGamepad(gamepad);
            return false;
        });
    }

    void WindowInput::OnGamepad(const GamepadEvent& event)
    {
        const GamepadState& state = event.GetState();
        const GamepadState before = std::exchange(m_gamepads.at(event.GetIndex()), state);

        bool used = IsPushed(state);

        for (std::size_t index = 0; index < kGamepadButtonCount; ++index)
        {
            const auto button = static_cast<GamepadButton>(index);
            if (state.IsDown(button) && !before.IsDown(button))
            {
                m_pending.GamepadButtons.set(index);
                used = true;
            }
        }

        if (used)
            m_pending.Device = state.Device;
    }

    void WindowInput::Update()
    {
        m_last = std::exchange(m_pending, {});
    }

    bool WindowInput::IsKeyDown(KeyPosition key) const
    {
        return m_keys.test(static_cast<std::size_t>(key));
    }

    bool WindowInput::IsMouseButtonDown(MouseButton button) const
    {
        return m_buttons.test(static_cast<std::size_t>(button));
    }

    bool WindowInput::WasPressed(KeyPosition key) const
    {
        return m_last.Keys.test(static_cast<std::size_t>(key));
    }

    bool WindowInput::WasPressed(MouseButton button) const
    {
        return m_last.Buttons.test(static_cast<std::size_t>(button));
    }

    bool WindowInput::WasPressed(GamepadButton button) const
    {
        return m_last.GamepadButtons.test(static_cast<std::size_t>(button));
    }

    bool WindowInput::IsGamepadButtonDown(GamepadButton button) const
    {
        return std::ranges::any_of(m_gamepads, [button](const GamepadState& gamepad) { return gamepad.IsDown(button); });
    }

    float WindowInput::GetPressure(GamepadButton button) const
    {
        float furthest = 0.0f;
        for (const GamepadState& gamepad : m_gamepads)
            furthest = std::max(furthest, gamepad.GetPressure(button));

        return WithoutDeadZone(furthest);
    }

    glm::vec2 WindowInput::GetStick(GamepadStick stick) const
    {
        glm::vec2 furthest(0.0f);
        for (const GamepadState& gamepad : m_gamepads)
        {
            const glm::vec2 pushed = gamepad.Sticks[static_cast<std::size_t>(stick)];
            if (glm::length(pushed) > glm::length(furthest))
                furthest = pushed;
        }

        return WithoutDeadZone(furthest);
    }
}
