#pragma once
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <glm/vec2.hpp>

#include "crimson/core/window_input.hpp"
#include "crimson/core/window.hpp"
#include "crimson/runtime/input.hpp"
#include "crimson/scene/project/input_actions.hpp"
#include "crimson/types/action_id.hpp"
#include "crimson/types/type_builder.hpp"

namespace crimson
{
    class Scope;

    // Turns the action maps it was asked for on, and all others off, while it or a copy of it lives and no newer one does. It
    // has no way back to the service, so it may outlive the game.
    class InputFocus
    {
    public:
        InputFocus() = default; // of nothing
    private:
        friend class InputService;
        explicit InputFocus(std::vector<InputMap> maps) : m_maps(std::make_shared<const std::vector<InputMap>>(std::move(maps))) {}

        std::shared_ptr<const std::vector<InputMap>> m_maps;
    };

    // What the player does, as the project's actions. Who asks it never sees a key or which device is used.
    //
    // It is asked the same way in every stage. A press, a release and a motion are told once in the stages of the frame, and
    // once in the fixed ones, by the next step that runs. An action that is empty, unknown or in a map that is off reads as
    // nothing.
    class InputService
    {
    public:
        // The actions have the player's own bindings already (input_actions::Apply). The window is asked what its keys are
        // called, and has to outlive the service.
        InputService(InputActions actions, const Window& window);

        // Went down or up in this frame, or since the step before. A quick tap can be both.
        [[nodiscard]] bool Pressed(InputButton button) const;
        [[nodiscard]] bool Released(InputButton button) const;

        // Down since a press. One that was down before its map turned on isn't, until it is pressed again.
        [[nodiscard]] bool Held(InputButton button) const;

        [[nodiscard]] float Value(InputAxis axis) const;              // -1 to 1
        [[nodiscard]] glm::vec2 Value(InputDirection direction) const; // no longer than 1, right and up are positive
        [[nodiscard]] glm::vec2 Value(InputMotion motion) const;       // degrees to turn, right and up are positive

        // Exactly these maps are on from the next frame, until it is let go
        [[nodiscard]] InputFocus Focus(std::vector<InputMap> maps);

        // The one that was used last
        [[nodiscard]] InputDevice Device() const { return m_device; }

        // What the player presses or moves for the action on that device, like "Space" or "W / S / A / D". Empty for nothing.
        [[nodiscard]] std::string ButtonName(ActionID action) const;

        // For the systems that AddInput adds: a frame starts, a step starts, and the steps of the frame are over
        void BeginFrame(const WindowInput& input, float seconds);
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
            Reading Frame;    // what the frame's stages see
            Reading NextStep; // what came since the last step
            Reading Step;     // what the fixed stages see
        };

        // Of the stage that runs, and nothing for an action that isn't there or is of another kind
        [[nodiscard]] Reading Read(ActionID action, ActionKind kind) const;
    private:
        const Window& m_window;
        std::unordered_map<ActionID, ActionState> m_actions;
        std::vector<InputMap> m_onAtStart;
        std::vector<std::weak_ptr<const std::vector<InputMap>>> m_focuses; // the newest last
        InputDevice m_device = InputDevice::KeyboardMouse;
        bool m_inStep = false;
    };

    inline void Describe(TypeBuilder<InputService>& service) { service.Named("InputService"); }

    // Gives a game its input: the WindowInput as a service, an InputService that reads it, and the systems that tell the service where
    // the frame is. The window is only asked what its keys are called in the layout in use, for ButtonName. Both the WindowInput and
    // the window have to outlive the game. Call it before any other system is added to the engine's scope, as those would run
    // first.
    void AddInput(Scope& engine, WindowInput& input, const Window& window, InputActions actions);
}
