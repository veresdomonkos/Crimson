#include "crimson/scene/project/input_actions.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <map>
#include <stdexcept>
#include <type_traits>
#include <unordered_set>
#include <utility>

#include "crimson/assets/value_json.hpp"
#include "crimson/core/input_names.hpp"

namespace crimson::input_actions
{
    namespace
    {
        template <typename E>
        const EnumName& NameOf(E value)
        {
            return EnumNames<E>::Values[static_cast<std::size_t>(value)];
        }

        template <typename E>
        void AddAll(std::vector<InputControl>& controls)
        {
            for (std::size_t index = 0; index < EnumNames<E>::Values.size(); ++index)
                controls.emplace_back(static_cast<E>(index));
        }

        bool IsPressable(const InputControl& control)
        {
            return std::holds_alternative<KeyPosition>(control) || std::holds_alternative<MouseButton>(control) || std::holds_alternative<GamepadButton>(control);
        }

        // In files, like "keyboard/w" or "gamepad/leftStick"
        std::string TextOf(const InputControl& control)
        {
            return std::visit([&]<typename T>(const T& value) -> std::string
            {
                if constexpr (std::is_same_v<T, MouseMove>)
                {
                    return "mouse/move";
                }
                else
                {
                    const std::string_view device = std::is_same_v<T, KeyPosition> ? "keyboard" : std::is_same_v<T, MouseButton> ? "mouse" : "gamepad";
                    return std::format("{}/{}", device, NameOf(value).Key);
                }
            }, control);
        }

        // These throw what is wrong with the JSON, which Read and ReadPlayer give back as their error

        InputControl ReadControl(const Json& json)
        {
            const std::string text = json.get<std::string>();
            const std::span<const InputControl> controls = Controls();
            const auto found = std::ranges::find(controls, text, TextOf);

            if (found == controls.end())
                throw std::runtime_error(std::format("there is no control '{}'", text));

            return *found;
        }

        template <typename E>
        E ReadEnum(const Json& json, std::string_view what)
        {
            const std::string key = json.get<std::string>();
            const auto& names = EnumNames<E>::Values;
            const auto found = std::ranges::find(names, key, &EnumName::Key);

            if (found == names.end())
                throw std::runtime_error(std::format("there is no {} '{}'", what, key));

            return static_cast<E>(found - names.begin());
        }

        std::vector<ActionBinding> ReadBindings(const Json& json, bool onGamepad)
        {
            std::vector<ActionBinding> bindings;

            for (const Json& entry : json)
            {
                ActionBinding binding{ ReadControl(entry.at("control")) };
                if (const auto part = entry.find("part"); part != entry.end())
                    binding.Part = ReadEnum<ActionPart>(*part, "part");

                if (IsOnGamepad(binding.Control) != onGamepad)
                    throw std::runtime_error(std::format("'{}' is on another device", TextOf(binding.Control)));

                bindings.push_back(binding);
            }

            return bindings;
        }

        Json WriteBindings(const std::vector<ActionBinding>& bindings)
        {
            Json list = Json::array();

            for (const ActionBinding& binding : bindings)
            {
                Json entry{ { "control", TextOf(binding.Control) } };
                if (binding.Part != ActionPart::Whole)
                    entry["part"] = NameOf(binding.Part).Key;

                list.push_back(std::move(entry));
            }

            return list;
        }

        InputAction ReadAction(const Json& json)
        {
            InputAction action;
            action.Id = ActionID::FromString(json.at("id").get<std::string>());
            action.Name = json.at("name").get<std::string>();
            action.Kind = ReadEnum<ActionKind>(json.at("kind"), "kind of action");

            if (const auto bindings = json.find("keyboardMouse"); bindings != json.end())
                action.KeyboardMouse = ReadBindings(*bindings, false);
            if (const auto bindings = json.find("gamepad"); bindings != json.end())
                action.Gamepad = ReadBindings(*bindings, true);

            for (const std::vector<ActionBinding>* bindings : { &action.KeyboardMouse, &action.Gamepad })
            {
                for (const ActionBinding& binding : *bindings)
                {
                    if (!Fits(action.Kind, binding))
                        throw std::runtime_error(std::format("'{}' doesn't fit the action '{}'", TextOf(binding.Control), action.Name));
                }
            }

            action.MouseSpeed = json.value("mouseSpeed", action.MouseSpeed);
            action.StickSpeed = json.value("stickSpeed", action.StickSpeed);
            return action;
        }

        Json WriteAction(const InputAction& action)
        {
            Json json{ { "id", action.Id.ToString() }, { "name", action.Name }, { "kind", NameOf(action.Kind).Key },
                       { "keyboardMouse", WriteBindings(action.KeyboardMouse) }, { "gamepad", WriteBindings(action.Gamepad) } };

            if (action.Kind == ActionKind::Motion)
            {
                json["mouseSpeed"] = ShortNumber(action.MouseSpeed);
                json["stickSpeed"] = ShortNumber(action.StickSpeed);
            }

            return json;
        }
    }

    InputActions Starter()
    {
        const InputAction move{
            .Id = default_actions::kMove.Id, .Name = "Move", .Kind = ActionKind::Direction,
            .KeyboardMouse = { { KeyPosition::W, ActionPart::Up }, { KeyPosition::S, ActionPart::Down },
                               { KeyPosition::A, ActionPart::Left }, { KeyPosition::D, ActionPart::Right } },
            .Gamepad = { { GamepadStick::Left } } };

        const InputAction look{ .Id = default_actions::kLook.Id, .Name = "Look", .Kind = ActionKind::Motion,
                                .KeyboardMouse = { { MouseMove{} } }, .Gamepad = { { GamepadStick::Right } } };

        const InputAction jump{ .Id = default_actions::kJump.Id, .Name = "Jump", .Kind = ActionKind::Button,
                                .KeyboardMouse = { { KeyPosition::Space } }, .Gamepad = { { GamepadButton::South } } };

        const InputAction grab{ .Id = default_actions::kGrab.Id, .Name = "Grab", .Kind = ActionKind::Button,
                                .KeyboardMouse = { { MouseButton::Left } }, .Gamepad = { { GamepadButton::RightTrigger } } };

        return { { ActionMap{ .Id = default_actions::kGameplay, .Name = "Gameplay", .Actions = { move, look, jump, grab } } } };
    }

    std::span<const InputControl> Controls()
    {
        static const std::vector<InputControl> controls = []
        {
            std::vector<InputControl> all;
            AddAll<KeyPosition>(all);
            AddAll<MouseButton>(all);
            all.emplace_back(MouseMove{});
            AddAll<GamepadButton>(all);
            AddAll<GamepadStick>(all);
            AddAll<GamepadStickAxis>(all);
            return all;
        }();

        return controls;
    }

    bool IsOnGamepad(const InputControl& control)
    {
        return std::holds_alternative<GamepadButton>(control) || std::holds_alternative<GamepadStick>(control)
            || std::holds_alternative<GamepadStickAxis>(control);
    }

    bool Fits(ActionKind kind, const ActionBinding& binding)
    {
        const InputControl& control = binding.Control;
        const bool whole = binding.Part == ActionPart::Whole;
        const bool alongAxis = binding.Part == ActionPart::Negative || binding.Part == ActionPart::Positive;

        switch (kind)
        {
            case ActionKind::Button:    return whole && IsPressable(control);
            case ActionKind::Axis:      return whole ? std::holds_alternative<GamepadStickAxis>(control) : alongAxis && IsPressable(control);
            case ActionKind::Direction: return whole ? std::holds_alternative<GamepadStick>(control) : !alongAxis && IsPressable(control);
            case ActionKind::Motion:    return whole && (std::holds_alternative<MouseMove>(control) || std::holds_alternative<GamepadStick>(control));
        }

        return false;
    }

    std::string Label(const InputControl& control, InputDevice device, const Window& window)
    {
        if (const auto* button = std::get_if<GamepadButton>(&control); button && device == InputDevice::PlayStation)
            return std::string(kPlayStationLabels[static_cast<std::size_t>(*button)]);

        return std::visit([&window]<typename T>(const T& value) -> std::string
        {
            if constexpr (std::is_same_v<T, MouseMove>)
                return "Mouse";
            else if constexpr (std::is_same_v<T, KeyPosition>)
                return window.GetKeyLabel(value);
            else
                return std::string(NameOf(value).Label);
        }, control);
    }

    std::expected<InputActions, std::string> Read(const nlohmann::ordered_json& json)
    {
        try
        {
            InputActions actions;
            std::unordered_set<AssetID> ids;

            const auto isNew = [&ids](const AssetID& id, const std::string& name)
            {
                if (!ids.insert(id).second)
                    throw std::runtime_error(std::format("'{}' has the id of another one", name));
            };

            for (const Json& entry : json.at("maps"))
            {
                ActionMap map{ .Id = { AssetID::FromString(entry.at("id").get<std::string>()) }, .Name = entry.at("name").get<std::string>(),
                               .OnAtStart = entry.value("onAtStart", true) };
                isNew(map.Id.Uuid, map.Name);

                for (const Json& written : entry.at("actions"))
                {
                    map.Actions.push_back(ReadAction(written));
                    isNew(map.Actions.back().Id.Uuid, map.Actions.back().Name);
                }

                actions.Maps.push_back(std::move(map));
            }

            return actions;
        }
        catch (const std::exception& error)
        {
            return std::unexpected(error.what());
        }
    }

    nlohmann::ordered_json Write(const InputActions& actions)
    {
        Json maps = Json::array();

        for (const ActionMap& map : actions.Maps)
        {
            Json list = Json::array();
            for (const InputAction& action : map.Actions)
                list.push_back(WriteAction(action));

            maps.push_back({ { "id", map.Id.Uuid.ToString() }, { "name", map.Name }, { "onAtStart", map.OnAtStart }, { "actions", std::move(list) } });
        }

        return { { "maps", std::move(maps) } };
    }

    std::expected<PlayerBindings, std::string> ReadPlayer(const nlohmann::ordered_json& json)
    {
        try
        {
            PlayerBindings bindings;

            for (const auto& [id, entry] : json.items())
            {
                PlayerBinding& binding = bindings.Actions[ActionID::FromString(id)];

                if (const auto changed = entry.find("keyboardMouse"); changed != entry.end())
                    binding.KeyboardMouse = ReadBindings(*changed, false);
                if (const auto changed = entry.find("gamepad"); changed != entry.end())
                    binding.Gamepad = ReadBindings(*changed, true);
            }

            return bindings;
        }
        catch (const std::exception& error)
        {
            return std::unexpected(error.what());
        }
    }

    nlohmann::ordered_json WritePlayer(const PlayerBindings& bindings)
    {
        // Sorted, for the file to be written the same every time
        std::map<std::string, Json> sorted;

        for (const auto& [id, binding] : bindings.Actions)
        {
            Json entry = Json::object();
            if (binding.KeyboardMouse)
                entry["keyboardMouse"] = WriteBindings(*binding.KeyboardMouse);
            if (binding.Gamepad)
                entry["gamepad"] = WriteBindings(*binding.Gamepad);

            sorted.emplace(id.ToString(), std::move(entry));
        }

        Json json = Json::object();
        for (auto& [id, entry] : sorted)
            json[id] = std::move(entry);

        return json;
    }

    InputActions Apply(InputActions actions, const PlayerBindings& bindings)
    {
        for (ActionMap& map : actions.Maps)
        {
            for (InputAction& action : map.Actions)
            {
                const auto changed = bindings.Actions.find(action.Id);
                if (changed == bindings.Actions.end())
                    continue;

                action.KeyboardMouse = changed->second.KeyboardMouse.value_or(action.KeyboardMouse);
                action.Gamepad = changed->second.Gamepad.value_or(action.Gamepad);
            }
        }

        return actions;
    }
}
