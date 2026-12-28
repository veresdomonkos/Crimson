#pragma once

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>

#include <glm/vec2.hpp>

#include "crimson/core/keys.hpp"

namespace crimson
{
    enum class EventType
    {
        WindowClose,
        WindowResize,
        WindowFocus,
        KeyPress,
        KeyRelease,
        TextInput,
        MouseButtonPress,
        MouseButtonRelease,
        MouseMove,
        MouseLeave,
        MouseScroll,
        GamepadChange
    };

    class WindowEvent
    {
    public:
        virtual ~WindowEvent() = default;

        virtual EventType GetType() const = 0;
        bool Handled;
    };

    using EventCallback = std::function<void(WindowEvent&)>;

    class EventDispatcher
    {
    public:
        EventDispatcher(WindowEvent& event) : m_event(event) {}

        template <typename T>
        bool Dispatch(const std::function<bool(T& event)>& handler)
        {
            if (m_event.GetType() == T::GetStaticType())
            {
                T& concreteEvent = static_cast<T&>(m_event);
                concreteEvent.Handled = handler(concreteEvent);
                return true;
            }

            return false;
        }

    private:
        WindowEvent& m_event;
    };

#define REGISTER_EVENT(x) \
static EventType GetStaticType() { return EventType::x; } \
virtual EventType GetType() const override { return GetStaticType(); }

    class WindowCloseEvent : public WindowEvent
    {
    public:
        REGISTER_EVENT(WindowClose)
    };

    class WindowResizeEvent : public WindowEvent
    {
    public:
        REGISTER_EVENT(WindowResize)

        explicit WindowResizeEvent(uint32_t width, uint32_t height)
            : m_width(width), m_height(height) {}

        [[nodiscard]] uint32_t GetWidth() const { return m_width; }
        [[nodiscard]] uint32_t GetHeight() const { return m_height; }
    private:
        uint32_t m_width;
        uint32_t m_height;
    };

    class WindowFocusEvent : public WindowEvent
    {
    public:
        REGISTER_EVENT(WindowFocus)

        explicit WindowFocusEvent(bool focused) : m_focused(focused) {}

        [[nodiscard]] bool IsFocused() const { return m_focused; }
    private:
        bool m_focused;
    };

    class KeyPressEvent : public WindowEvent
    {
    public:
        REGISTER_EVENT(KeyPress)

        KeyPressEvent(KeyPosition position, std::optional<Key> key, KeyModifiers modifiers, bool isRepeat)
            : m_position(position), m_key(key), m_modifiers(modifiers), m_isRepeat(isRepeat) {}

        [[nodiscard]] KeyPosition GetPosition() const { return m_position; }

        // None for one that types something without a name here, like an accented letter
        [[nodiscard]] std::optional<Key> GetKey() const { return m_key; }
        [[nodiscard]] KeyModifiers GetModifiers() const { return m_modifiers; }
        [[nodiscard]] bool IsRepeat() const { return m_isRepeat; }
    private:
        KeyPosition m_position;
        std::optional<Key> m_key;
        KeyModifiers m_modifiers;
        bool m_isRepeat;
    };

    class KeyReleaseEvent : public WindowEvent
    {
    public:
        REGISTER_EVENT(KeyRelease)

        KeyReleaseEvent(KeyPosition position, std::optional<Key> key, KeyModifiers modifiers)
            : m_position(position), m_key(key), m_modifiers(modifiers) {}

        [[nodiscard]] KeyPosition GetPosition() const { return m_position; }

        // The same as in the press, also when the layout was switched while the key was held
        [[nodiscard]] std::optional<Key> GetKey() const { return m_key; }
        [[nodiscard]] KeyModifiers GetModifiers() const { return m_modifiers; }
    private:
        KeyPosition m_position;
        std::optional<Key> m_key;
        KeyModifiers m_modifiers;
    };

    // Text typed, which the keyboard layout and the modifiers have decided. Only sent while the window was asked for it
    // (Window::SetTextInput).
    class TextInputEvent : public WindowEvent
    {
    public:
        REGISTER_EVENT(TextInput)

        explicit TextInputEvent(std::string text) : m_text(std::move(text)) {}

        [[nodiscard]] const std::string& GetText() const { return m_text; } // in UTF-8
    private:
        std::string m_text;
    };

    class MouseButtonPressEvent : public WindowEvent
    {
    public:
        REGISTER_EVENT(MouseButtonPress)

        MouseButtonPressEvent(MouseButton button, KeyModifiers modifiers) : m_button(button), m_modifiers(modifiers) {}

        [[nodiscard]] MouseButton GetButton() const { return m_button; }
        [[nodiscard]] KeyModifiers GetModifiers() const { return m_modifiers; }
    private:
        MouseButton m_button;
        KeyModifiers m_modifiers;
    };

    class MouseButtonReleaseEvent : public WindowEvent
    {
    public:
        REGISTER_EVENT(MouseButtonRelease)

        MouseButtonReleaseEvent(MouseButton button, KeyModifiers modifiers) : m_button(button), m_modifiers(modifiers) {}

        [[nodiscard]] MouseButton GetButton() const { return m_button; }
        [[nodiscard]] KeyModifiers GetModifiers() const { return m_modifiers; }
    private:
        MouseButton m_button;
        KeyModifiers m_modifiers;
    };

    class MouseMoveEvent : public WindowEvent
    {
    public:
        REGISTER_EVENT(MouseMove)

        // The position is in window coordinates, and the delta is how far the mouse moved since the event before
        MouseMoveEvent(glm::vec2 position, glm::vec2 delta) : m_position(position), m_delta(delta) {}

        [[nodiscard]] glm::vec2 GetPosition() const { return m_position; }
        [[nodiscard]] glm::vec2 GetDelta() const { return m_delta; }
    private:
        glm::vec2 m_position;
        glm::vec2 m_delta;
    };

    class MouseLeaveEvent : public WindowEvent
    {
    public:
        REGISTER_EVENT(MouseLeave)
    };

    class MouseScrollEvent : public WindowEvent
    {
    public:
        REGISTER_EVENT(MouseScroll)

        // In notches, right and up, away from the user, are positive
        explicit MouseScrollEvent(glm::vec2 offset) : m_offset(offset) {}

        [[nodiscard]] glm::vec2 GetOffset() const { return m_offset; }
    private:
        glm::vec2 m_offset;
    };

    // Everything about a gamepad at one moment. One that isn't connected is at rest.
    struct GamepadState
    {
        std::bitset<kGamepadButtonCount> Buttons; // without the triggers
        std::array<glm::vec2, kGamepadStickCount> Sticks{}; // -1 to 1, right and up are positive
        float LeftTrigger = 0.0f;                           // 0 to 1
        float RightTrigger = 0.0f;
        InputDevice Device = InputDevice::Xbox;

        bool operator==(const GamepadState&) const = default;

        // How far it is pressed, which is all or nothing for one that isn't a trigger
        [[nodiscard]] float GetPressure(GamepadButton button) const
        {
            switch (button)
            {
                case GamepadButton::LeftTrigger:  return LeftTrigger;
                case GamepadButton::RightTrigger: return RightTrigger;
                default:                          return Buttons.test(static_cast<std::size_t>(button)) ? 1.0f : 0.0f;
            }
        }

        [[nodiscard]] bool IsDown(GamepadButton button) const { return GetPressure(button) > 0.5f; }
    };

    // A gamepad isn't as it was before, which has all of its new state
    class GamepadEvent : public WindowEvent
    {
    public:
        REGISTER_EVENT(GamepadChange)

        // The index is below kGamepadCount, and stays the same while the gamepad is connected
        GamepadEvent(std::size_t index, const GamepadState& state) : m_index(index), m_state(state) {}

        [[nodiscard]] std::size_t GetIndex() const { return m_index; }
        [[nodiscard]] const GamepadState& GetState() const { return m_state; }
    private:
        std::size_t m_index;
        GamepadState m_state;
    };
}
