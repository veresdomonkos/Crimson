#pragma once
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <glm/vec2.hpp>

#include "crimson/core/window.hpp"
#include "crimson/core/window_input.hpp"
#include "crimson/game/frame_part.hpp"
#include "crimson/game/input.hpp"
#include "crimson/scene/project/input_actions.hpp"
#include "crimson/reflection/action_id.hpp"
#include "crimson/reflection/type_builder.hpp"

namespace crimson
{
    // The Input that the player's devices give, by the bindings of the actions
    class DeviceInput final : public Input, public FramePart
    {
    public:
        // The actions have the player's own bindings already (input_actions::Apply). The window is only asked what its keys are
        // called in the layout in use, for ButtonName. It and the devices have to outlive this.
        DeviceInput(InputActions actions, const Window& window, const WindowInput& devices);

        [[nodiscard]] bool Pressed(InputButton button) const override;
        [[nodiscard]] bool Released(InputButton button) const override;
        [[nodiscard]] bool Held(InputButton button) const override;

        [[nodiscard]] float Value(InputAxis axis) const override;
        [[nodiscard]] glm::vec2 Value(InputDirection direction) const override;
        [[nodiscard]] glm::vec2 Value(InputMotion motion) const override;

        Event<>& OnPressed(InputButton button) override { return m_events[button.Id].Pressed; }
        Event<>& OnReleased(InputButton button) override { return m_events[button.Id].Released; }
        Event<float>& OnChanged(InputAxis axis) override { return m_events[axis.Id].AxisChanged; }
        Event<glm::vec2>& OnChanged(InputDirection direction) override { return m_events[direction.Id].DirectionChanged; }
        Event<glm::vec2>& OnMoved(InputMotion motion) override { return m_events[motion.Id].Moved; }

        [[nodiscard]] InputFocus Focus(std::vector<InputMap> maps) override;
        [[nodiscard]] InputDevice Device() const override { return m_device; }
        [[nodiscard]] std::string ButtonName(ActionID action) const override;

        void BeginFrame(float seconds) override;
        void SendEvents() override;
        void BeginStep() override;
        void EndSteps() override;
    private:
        struct Reading
        {
            bool Held = false;
            bool Pressed = false;
            bool Released = false;
            glm::vec2 Value{ 0.0f }; // an axis has it in x
        };

        struct ActionState
        {
            InputMap Map;
            InputAction Action;
            Reading Frame;    // what Update and LateUpdate see
            Reading NextStep; // what came since the last step
            Reading Step;     // what the callbacks around physics see
            bool IsChanged = false; // the value, from the frame before
        };

        // Only those of the action's kind are ever sent
        struct ActionEvents
        {
            Event<> Pressed;
            Event<> Released;
            Event<float> AxisChanged;
            Event<glm::vec2> DirectionChanged;
            Event<glm::vec2> Moved;
        };

        // Of the callbacks that run, and nothing for an action that isn't there or is of another kind
        [[nodiscard]] Reading Read(ActionID action, ActionKind kind) const;
    private:
        const Window& m_window;
        const WindowInput& m_devices;
        std::unordered_map<ActionID, ActionState> m_actions;
        std::unordered_map<ActionID, ActionEvents> m_events; // of what was asked for, which a handler can add to
        std::vector<InputMap> m_onAtStart;
        std::vector<std::weak_ptr<const std::vector<InputMap>>> m_focuses; // the newest last
        InputDevice m_device = InputDevice::KeyboardMouse;
        bool m_inStep = false;
    };

    inline void Describe(TypeBuilder<DeviceInput>& input) { input.Named("Device Input"); }
}
