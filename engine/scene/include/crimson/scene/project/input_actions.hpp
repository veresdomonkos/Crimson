#pragma once
#include <array>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "crimson/core/enum_names.hpp"
#include "crimson/core/keys.hpp"
#include "crimson/core/window.hpp"
#include "crimson/reflection/action_id.hpp"

namespace crimson
{
    // How far the mouse moves
    struct MouseMove
    {
        bool operator==(const MouseMove&) const = default;
    };

    // One axis of a stick, for an action that has only one
    enum class GamepadStickAxis { LeftX, LeftY, RightX, RightY };

    template <>
    struct EnumNames<GamepadStickAxis>
    {
        static constexpr std::array Values = {
            EnumName{ "leftStickX", "Left Stick X" }, EnumName{ "leftStickY", "Left Stick Y" },
            EnumName{ "rightStickX", "Right Stick X" }, EnumName{ "rightStickY", "Right Stick Y" }
        };
    };

    // One thing on a device that is pressed or moved. A key is where it is, so that W, A, S and D stay next to each other on
    // every layout.
    using InputControl = std::variant<KeyPosition, MouseButton, MouseMove, GamepadButton, GamepadStick, GamepadStickAxis>;

    // Which way a control pushes its action. Whole is a button's press, or a stick or the mouse for all of the value.
    enum class ActionPart { Whole, Negative, Positive, Up, Down, Left, Right };

    template <>
    struct EnumNames<ActionPart>
    {
        static constexpr std::array Values = {
            EnumName{ "whole", "Control" }, EnumName{ "negative", "Negative" }, EnumName{ "positive", "Positive" },
            EnumName{ "up", "Up" }, EnumName{ "down", "Down" }, EnumName{ "left", "Left" }, EnumName{ "right", "Right" }
        };
    };

    struct ActionBinding
    {
        InputControl Control;
        ActionPart Part = ActionPart::Whole;

        bool operator==(const ActionBinding&) const = default;
    };

    // Something the player can do, and what does it on each kind of device
    struct InputAction
    {
        ActionID Id;
        std::string Name;
        ActionKind Kind = ActionKind::Button; // chosen when it is added, and not changed after

        std::vector<ActionBinding> KeyboardMouse;
        std::vector<ActionBinding> Gamepad;

        // Only of a motion
        float MouseSpeed = 0.1f;   // in degrees per pixel
        float StickSpeed = 180.0f; // in degrees per second

        bool operator==(const InputAction&) const = default;
    };

    // Names an action map in code
    struct InputMap
    {
        AssetID Uuid;

        bool operator==(const InputMap&) const = default;
    };

    // Actions that are on and off together, like those of a menu
    struct ActionMap
    {
        InputMap Id;
        std::string Name;
        bool OnAtStart = true;
        std::vector<InputAction> Actions;

        bool operator==(const ActionMap&) const = default;
    };

    // The project's actions, which are defined only here
    struct InputActions
    {
        std::vector<ActionMap> Maps;

        bool operator==(const InputActions&) const = default;
    };

    // What a player changed of an action. A device without a value is as the project has it.
    struct PlayerBinding
    {
        std::optional<std::vector<ActionBinding>> KeyboardMouse;
        std::optional<std::vector<ActionBinding>> Gamepad;

        bool operator==(const PlayerBinding&) const = default;
    };

    struct PlayerBindings
    {
        std::unordered_map<ActionID, PlayerBinding> Actions;

        bool operator==(const PlayerBindings&) const = default;
    };

    // What a project starts with. The ids are the same in every project, so that a C++ component can have one as a default.
    namespace default_actions
    {
        inline constexpr InputMap kGameplay{ { { 0x74, 0xe4, 0x17, 0xfc, 0xeb, 0x63, 0x4a, 0x07, 0xac, 0x5f, 0xbf, 0x51, 0x4a, 0x58, 0xba, 0x56 } } };
        inline constexpr InputDirection kMove{ { { { 0x63, 0x4d, 0xdd, 0xb5, 0x46, 0x28, 0x40, 0x77, 0x96, 0x79, 0x7e, 0x43, 0xf4, 0xfb, 0x5e, 0x9e } } } };
        inline constexpr InputMotion kLook{ { { { 0xba, 0x5f, 0xc8, 0xfb, 0x05, 0xb5, 0x41, 0xd3, 0x95, 0x6a, 0x44, 0xfe, 0x66, 0x4b, 0x53, 0x5d } } } };
        inline constexpr InputButton kJump{ { { { 0x89, 0x71, 0x18, 0x56, 0xfd, 0x85, 0x40, 0x24, 0xb4, 0x65, 0x27, 0x93, 0xf8, 0xfb, 0xaf, 0xa8 } } } };
        inline constexpr InputButton kGrab{ { { { 0x69, 0xda, 0xfe, 0xf1, 0x5c, 0xba, 0x47, 0x38, 0x99, 0xe4, 0x82, 0x73, 0xa3, 0xd5, 0x48, 0x9f } } } };
    }

    namespace input_actions
    {
        // One map with the default actions
        [[nodiscard]] InputActions Starter();

        // Every control there is, in the order of the InputControl's types
        [[nodiscard]] std::span<const InputControl> Controls();

        // On a gamepad, and otherwise on the keyboard or the mouse
        [[nodiscard]] bool IsOnGamepad(const InputControl& control);

        // Whether an action of the kind can be bound so
        [[nodiscard]] bool Fits(ActionKind kind, const ActionBinding& binding);

        // What is printed on it, which depends on the device for a gamepad, and on the layout, which the window knows, for a key
        [[nodiscard]] std::string Label(const InputControl& control, InputDevice device, const Window& window);

        // The error says what is wrong with the first thing that can't be read, and nothing is read then
        [[nodiscard]] std::expected<InputActions, std::string> Read(const nlohmann::ordered_json& json);
        [[nodiscard]] nlohmann::ordered_json Write(const InputActions& actions);

        [[nodiscard]] std::expected<PlayerBindings, std::string> ReadPlayer(const nlohmann::ordered_json& json);
        [[nodiscard]] nlohmann::ordered_json WritePlayer(const PlayerBindings& bindings);

        // The project's actions with the player's bindings in place of its own
        [[nodiscard]] InputActions Apply(InputActions actions, const PlayerBindings& bindings);
    }
}
