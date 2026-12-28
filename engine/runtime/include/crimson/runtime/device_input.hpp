#pragma once
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <glm/vec2.hpp>

#include "crimson/core/window.hpp"
#include "crimson/core/window_input.hpp"
#include "crimson/runtime/input.hpp"
#include "crimson/scene/project/input_actions.hpp"
#include "crimson/types/action_id.hpp"
#include "crimson/types/type_builder.hpp"

namespace crimson
{
    class Game;

    // The Input that the player's devices give, by the bindings of the actions
    class DeviceInput final : public Input
    {
    public:
        // The actions have the player's own bindings already (input_actions::Apply). The window is asked what its keys are
        // called, and has to outlive this.
        DeviceInput(InputActions actions, const Window& window);

        [[nodiscard]] bool Pressed(InputButton button) const override;
        [[nodiscard]] bool Released(InputButton button) const override;
        [[nodiscard]] bool Held(InputButton button) const override;

        [[nodiscard]] float Value(InputAxis axis) const override;
        [[nodiscard]] glm::vec2 Value(InputDirection direction) const override;
        [[nodiscard]] glm::vec2 Value(InputMotion motion) const override;

        [[nodiscard]] InputFocus Focus(std::vector<InputMap> maps) override;
        [[nodiscard]] InputDevice Device() const override { return m_device; }
        [[nodiscard]] std::string ButtonName(ActionID action) const override;

        // For the game, which drives it: a frame starts, a step starts, and the steps of the frame are over
        void BeginFrame(const WindowInput& devices, float seconds);
        void BeginStep();
        void EndSteps();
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
        };

        // Of the callbacks that run, and nothing for an action that isn't there or is of another kind
        [[nodiscard]] Reading Read(ActionID action, ActionKind kind) const;
    private:
        const Window& m_window;
        std::unordered_map<ActionID, ActionState> m_actions;
        std::vector<InputMap> m_onAtStart;
        std::vector<std::weak_ptr<const std::vector<InputMap>>> m_focuses; // the newest last
        InputDevice m_device = InputDevice::KeyboardMouse;
        bool m_inStep = false;
    };

    inline void Describe(TypeBuilder<DeviceInput>& input) { input.Named("Device Input"); }

    // Gives a game the Input that these devices give, before it starts. The window is only asked what its keys are called in the
    // layout in use, for ButtonName. Both have to outlive the game.
    void AddInput(Game& game, const WindowInput& devices, const Window& window, InputActions actions);
}
