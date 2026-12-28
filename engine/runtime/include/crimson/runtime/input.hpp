#pragma once
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <glm/vec2.hpp>

#include "crimson/scene/project/input_actions.hpp"
#include "crimson/types/action_id.hpp"
#include "crimson/types/type_builder.hpp"

namespace crimson
{
    // Turns the action maps it was asked for on, and all others off, while it or a copy of it lives and no newer one does. It
    // has no way back to the input, so it may outlive the game.
    class InputFocus
    {
    public:
        InputFocus() = default; // of nothing
    private:
        friend class DeviceInput;
        explicit InputFocus(std::vector<InputMap> maps) : m_maps(std::make_shared<const std::vector<InputMap>>(std::move(maps))) {}

        std::shared_ptr<const std::vector<InputMap>> m_maps;
    };

    // What the player does, as the project's actions. Who asks it never sees a key or which device is used.
    //
    // It is asked the same way in every callback. A press, a release and a motion are told once in the ones of the frame, and once in
    // those around physics, by the next step that runs. An action that is empty, unknown or in a map that is off reads as nothing.
    class Input
    {
    public:
        virtual ~Input() = default;

        // Went down or up in this frame, or since the step before. A quick tap can be both.
        [[nodiscard]] virtual bool Pressed(InputButton button) const = 0;
        [[nodiscard]] virtual bool Released(InputButton button) const = 0;

        // Down since a press. One that was down before its map turned on isn't, until it is pressed again.
        [[nodiscard]] virtual bool Held(InputButton button) const = 0;

        [[nodiscard]] virtual float Value(InputAxis axis) const = 0;               // -1 to 1
        [[nodiscard]] virtual glm::vec2 Value(InputDirection direction) const = 0; // no longer than 1, right and up are positive
        [[nodiscard]] virtual glm::vec2 Value(InputMotion motion) const = 0;       // degrees to turn, right and up are positive

        // Exactly these maps are on from the next frame, until it is let go
        [[nodiscard]] virtual InputFocus Focus(std::vector<InputMap> maps) = 0;

        // The one that was used last
        [[nodiscard]] virtual InputDevice Device() const = 0;

        // What the player presses or moves for the action on that device, like "Space" or "W / S / A / D". Empty for nothing.
        [[nodiscard]] virtual std::string ButtonName(ActionID action) const = 0;
    };

    inline void Describe(TypeBuilder<Input>& input) { input.Named("Input"); }
}
