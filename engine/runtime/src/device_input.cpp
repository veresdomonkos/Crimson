#include "crimson/runtime/device_input.hpp"

#include <algorithm>
#include <type_traits>
#include <utility>
#include <variant>

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include "crimson/runtime/game.hpp"
#include "crimson/runtime/scope.hpp"

namespace crimson
{
    static bool WasPressed(const WindowInput& input, const InputControl& control)
    {
        return std::visit([&input]<typename T>(const T& pressed)
        {
            if constexpr (requires { input.WasPressed(pressed); })
                return input.WasPressed(pressed);
            else
                return false; // it moves
        }, control);
    }

    // How far a control that is pressed is down, 0 to 1
    static float Pressure(const WindowInput& input, KeyPosition key) { return input.IsKeyDown(key) ? 1.0f : 0.0f; }
    static float Pressure(const WindowInput& input, MouseButton button) { return input.IsMouseButtonDown(button) ? 1.0f : 0.0f; }
    static float Pressure(const WindowInput& input, GamepadButton button) { return input.GetPressure(button); }

    static bool IsDown(const WindowInput& input, const InputControl& control)
    {
        return std::visit([&input]<typename T>(const T& pressed)
        {
            if constexpr (std::is_same_v<T, GamepadButton>)
                return input.IsGamepadButtonDown(pressed);
            else if constexpr (requires { Pressure(input, pressed); })
                return Pressure(input, pressed) > 0.0f;
            else
                return false;
        }, control);
    }

    // Which way a control that is pressed pushes the value
    static glm::vec2 Along(ActionPart part)
    {
        switch (part)
        {
            case ActionPart::Whole:    return { 0.0f, 0.0f };
            case ActionPart::Negative: return { -1.0f, 0.0f };
            case ActionPart::Positive: return { 1.0f, 0.0f };
            case ActionPart::Up:       return { 0.0f, 1.0f };
            case ActionPart::Down:     return { 0.0f, -1.0f };
            case ActionPart::Left:     return { -1.0f, 0.0f };
            case ActionPart::Right:    return { 1.0f, 0.0f };
        }

        return { 0.0f, 0.0f };
    }

    static float AxisOf(const WindowInput& input, GamepadStickAxis axis)
    {
        switch (axis)
        {
            case GamepadStickAxis::LeftX:  return input.GetStick(GamepadStick::Left).x;
            case GamepadStickAxis::LeftY:  return input.GetStick(GamepadStick::Left).y;
            case GamepadStickAxis::RightX: return input.GetStick(GamepadStick::Right).x;
            case GamepadStickAxis::RightY: return input.GetStick(GamepadStick::Right).y;
        }

        return 0.0f;
    }

    // How far the binding pushes its action, in pixels for the mouse
    static glm::vec2 Push(const WindowInput& input, const ActionBinding& binding)
    {
        return std::visit([&]<typename T>(const T& control) -> glm::vec2
        {
            if constexpr (std::is_same_v<T, MouseMove>)
                return input.GetMouseDelta() * glm::vec2(1.0f, -1.0f); // a window has down as positive
            else if constexpr (std::is_same_v<T, GamepadStick>)
                return input.GetStick(control);
            else if constexpr (std::is_same_v<T, GamepadStickAxis>)
                return { AxisOf(input, control), 0.0f };
            else
                return Along(binding.Part) * Pressure(input, control);
        }, binding.Control);
    }

    static glm::vec2 Push(const WindowInput& input, const std::vector<ActionBinding>& bindings)
    {
        glm::vec2 sum(0.0f);
        for (const ActionBinding& binding : bindings)
            sum += Push(input, binding);

        return sum;
    }

    static glm::vec2 ValueOf(const InputAction& action, const WindowInput& input, float seconds)
    {
        const glm::vec2 keyboardMouse = Push(input, action.KeyboardMouse);
        const glm::vec2 gamepad = Push(input, action.Gamepad);

        switch (action.Kind)
        {
            case ActionKind::Button:
                return glm::vec2(0.0f);
            case ActionKind::Axis:
                return glm::clamp(keyboardMouse + gamepad, -1.0f, 1.0f);
            case ActionKind::Direction:
            {
                const glm::vec2 sum = keyboardMouse + gamepad;
                return sum / std::max(glm::length(sum), 1.0f);
            }
            case ActionKind::Motion:
                // Only the stick's part has the time in it, as the mouse moved as far as it did however long the frame was
                return keyboardMouse * action.MouseSpeed + gamepad * action.StickSpeed * seconds;
        }

        return glm::vec2(0.0f);
    }

    // Whether the test is true of any control of the action
    template <typename Test>
    static bool AnyControl(const InputAction& action, const Test& test)
    {
        return std::ranges::any_of(action.KeyboardMouse, test, &ActionBinding::Control) || std::ranges::any_of(action.Gamepad, test, &ActionBinding::Control);
    }

    DeviceInput::DeviceInput(InputActions actions, const Window& window) : m_window(window)
    {
        for (ActionMap& map : actions.Maps)
        {
            if (map.OnAtStart)
                m_onAtStart.push_back(map.Id);

            for (InputAction& action : map.Actions)
            {
                const ActionID id = action.Id;
                m_actions.emplace(id, ActionState{ .Map = map.Id, .Action = std::move(action) });
            }
        }
    }

    bool DeviceInput::Pressed(InputButton button) const
    {
        return Read(button.Id, ActionKind::Button).Pressed;
    }

    bool DeviceInput::Released(InputButton button) const
    {
        return Read(button.Id, ActionKind::Button).Released;
    }

    bool DeviceInput::Held(InputButton button) const
    {
        return Read(button.Id, ActionKind::Button).Held;
    }

    float DeviceInput::Value(InputAxis axis) const
    {
        return Read(axis.Id, ActionKind::Axis).Value.x;
    }

    glm::vec2 DeviceInput::Value(InputDirection direction) const
    {
        return Read(direction.Id, ActionKind::Direction).Value;
    }

    glm::vec2 DeviceInput::Value(InputMotion motion) const
    {
        return Read(motion.Id, ActionKind::Motion).Value;
    }

    InputFocus DeviceInput::Focus(std::vector<InputMap> maps)
    {
        const InputFocus focus(std::move(maps));
        m_focuses.push_back(focus.m_maps);
        return focus;
    }

    std::string DeviceInput::ButtonName(ActionID action) const
    {
        const auto found = m_actions.find(action);
        if (found == m_actions.end())
            return {};

        const InputAction& bound = found->second.Action;
        std::string name;

        for (const ActionBinding& binding : m_device == InputDevice::KeyboardMouse ? bound.KeyboardMouse : bound.Gamepad)
        {
            if (!name.empty())
                name += " / ";

            name += input_actions::Label(binding.Control, m_device, m_window);
        }

        return name;
    }

    void DeviceInput::BeginFrame(const WindowInput& devices, float seconds)
    {
        m_device = devices.GetUsedDevice().value_or(m_device);

        std::erase_if(m_focuses, [](const auto& focus) { return focus.expired(); });
        const std::shared_ptr<const std::vector<InputMap>> focus = m_focuses.empty() ? nullptr : m_focuses.back().lock();
        const std::vector<InputMap>& maps = focus ? *focus : m_onAtStart;

        for (auto& [id, state] : m_actions)
        {
            const InputAction& action = state.Action;
            const bool on = std::ranges::contains(maps, state.Map);

            // Holding starts only with a press, so what is down when the map turns on does nothing
            const bool pressed = on && AnyControl(action, [&](const InputControl& control) { return WasPressed(devices, control); });
            const bool down = on && AnyControl(action, [&](const InputControl& control) { return IsDown(devices, control); });
            const bool started = state.Frame.Held || pressed;
            const glm::vec2 before = state.Frame.Value;

            state.Frame = { .Held = started && down, .Pressed = pressed, .Released = started && !down,
                            .Value = on ? ValueOf(action, devices, seconds) : glm::vec2(0.0f) };
            state.IsChanged = state.Frame.Value != before;

            Reading& next = state.NextStep;
            next.Held = state.Frame.Held;
            next.Pressed = next.Pressed || state.Frame.Pressed;
            next.Released = next.Released || state.Frame.Released;
            next.Value = action.Kind == ActionKind::Motion ? next.Value + state.Frame.Value : state.Frame.Value;
        }
    }

    void DeviceInput::SendEvents()
    {
        for (const auto& [id, state] : m_actions)
        {
            const auto found = m_events.find(id);
            if (found == m_events.end())
                continue;

            // Stays where it is while a handler asks for another one
            ActionEvents& events = found->second;
            const Reading& frame = state.Frame;

            switch (state.Action.Kind)
            {
                case ActionKind::Button:
                    if (frame.Pressed)
                        events.Pressed.Send();
                    if (frame.Released)
                        events.Released.Send();
                    break;
                case ActionKind::Axis:
                    if (state.IsChanged)
                        events.AxisChanged.Send(frame.Value.x);
                    break;
                case ActionKind::Direction:
                    if (state.IsChanged)
                        events.DirectionChanged.Send(frame.Value);
                    break;
                case ActionKind::Motion:
                    if (frame.Value != glm::vec2(0.0f))
                        events.Moved.Send(frame.Value);
                    break;
            }
        }
    }

    void DeviceInput::BeginStep()
    {
        m_inStep = true;

        for (auto& [id, state] : m_actions)
        {
            state.Step = state.NextStep;

            // Told now, while what is held or pushed still is in the next step
            state.NextStep.Pressed = false;
            state.NextStep.Released = false;
            if (state.Action.Kind == ActionKind::Motion)
                state.NextStep.Value = glm::vec2(0.0f);
        }
    }

    void DeviceInput::EndSteps()
    {
        m_inStep = false;
    }

    DeviceInput::Reading DeviceInput::Read(ActionID action, ActionKind kind) const
    {
        const auto found = m_actions.find(action);
        if (found == m_actions.end() || found->second.Action.Kind != kind)
            return {};

        return m_inStep ? found->second.Step : found->second.Frame;
    }

    void AddInput(Game& game, const WindowInput& devices, const Window& window, InputActions actions)
    {
        game.ReadWith(game.Top().AddAs<Input, DeviceInput>(std::move(actions), window), devices);
    }
}
