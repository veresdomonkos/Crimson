#include "crimson/editor/panels/input_page.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <functional>
#include <span>
#include <type_traits>
#include <utility>
#include <variant>

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/property_fields.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    // Of maps or of actions
    template <typename T>
    static std::vector<std::string> NamesOf(const std::vector<T>& list)
    {
        std::vector<std::string> names;
        for (const T& entry : list)
            names.push_back(entry.Name);

        return names;
    }

    // "Jump", or "Jump2" if there is one already
    static std::string FreeName(std::string_view wanted, const std::vector<std::string>& names)
    {
        std::string name(wanted);
        for (int number = 2; std::ranges::contains(names, name); ++number)
            name = std::format("{}{}", wanted, number);

        return name;
    }

    // Whether the control was just pressed, or is a stick that is pushed far enough to be meant
    static bool IsChosen(const Input& input, const InputControl& control)
    {
        constexpr float kMeant = 0.5f;

        const auto axis = [&](GamepadStick stick, int index) { return std::abs(input.GetStick(stick)[index]) > kMeant; };

        return std::visit([&]<typename T>(const T& value)
        {
            if constexpr (std::is_same_v<T, MouseMove>)
            {
                return input.GetMouseDelta() != glm::vec2(0.0f);
            }
            else if constexpr (std::is_same_v<T, GamepadStick>)
            {
                return glm::length(input.GetStick(value)) > kMeant;
            }
            else if constexpr (std::is_same_v<T, GamepadStickAxis>)
            {
                switch (value)
                {
                    case GamepadStickAxis::LeftX:  return axis(GamepadStick::Left, 0);
                    case GamepadStickAxis::LeftY:  return axis(GamepadStick::Left, 1);
                    case GamepadStickAxis::RightX: return axis(GamepadStick::Right, 0);
                    case GamepadStickAxis::RightY: return axis(GamepadStick::Right, 1);
                }

                return false;
            }
            else
            {
                return input.WasPressed(value);
            }
        }, control);
    }

    // The mouse is all there is for some, and listening for it would take it as soon as it moves
    static bool HasChoice(const std::vector<InputControl>& choices)
    {
        return choices.size() > 1;
    }

    static std::string_view ListenText(const std::vector<InputControl>& choices)
    {
        if (!input_actions::IsOnGamepad(choices.front()))
            return "Press a key";

        return std::holds_alternative<GamepadButton>(choices.front()) ? "Press a button" : "Move a stick";
    }

    static std::string ListenHint(const std::vector<InputControl>& choices)
    {
        return std::format("{}, or Esc", ListenText(choices));
    }

    // A row under the one it is about
    static void DrawWarning(std::string_view text)
    {
        ui::props::BeginRow("");
        ui::WrappedText(text, ui::theme::Warning);
        ui::props::EndRow(false);
    }

    // A name, and what deletes the thing it is the name of. Returns whether the name changed.
    static bool DrawName(std::string& name, const std::vector<std::string>& names, bool& remove)
    {
        bool changed = false;

        ui::props::BeginRow("Name");
        {
            const ui::Row row;
            ui::NextItemFills(ui::ButtonWidth("Delete") + ui::ItemSpacing().x);
            changed = ui::InputText("##Name", name);
            remove = ui::Button("Delete");
        }
        ui::props::EndRow(false);

        if (const std::string problem = input_page::NameProblem(name, names); !problem.empty())
            DrawWarning(problem + ". The input actions aren't saved until this is changed.");

        return changed;
    }

    namespace input_page
    {
        std::vector<InputControl> UsedTwice(const ActionMap& map)
        {
            std::vector<InputControl> used;
            std::vector<InputControl> twice;

            for (const InputAction& action : map.Actions)
            {
                for (const std::vector<ActionBinding>* bindings : { &action.KeyboardMouse, &action.Gamepad })
                {
                    for (const ActionBinding& binding : *bindings)
                    {
                        if (!std::ranges::contains(used, binding.Control))
                            used.push_back(binding.Control);
                        else if (!std::ranges::contains(twice, binding.Control))
                            twice.push_back(binding.Control);
                    }
                }
            }

            return twice;
        }

        std::string NameProblem(std::string_view name, const std::vector<std::string>& names)
        {
            if (name.empty())
                return "It has no name";

            const auto isDigit = [](unsigned char letter) { return letter >= '0' && letter <= '9'; };
            const auto isAllowed = [&](unsigned char letter)
            {
                return isDigit(letter) || letter == '_' || (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z');
            };

            if (!std::ranges::all_of(name, isAllowed) || isDigit(static_cast<unsigned char>(name.front())))
                return "A name has only letters, digits and _, and doesn't start with a digit";

            if (std::ranges::count(names, name) > 1)
                return "Another one has this name";

            return {};
        }

        // Whether every name in the list is
        template <typename T>
        static bool AreFine(const std::vector<T>& list)
        {
            const std::vector<std::string> names = NamesOf(list);
            return std::ranges::all_of(names, [&](const std::string& name) { return NameProblem(name, names).empty(); });
        }

        bool NamesAreFine(const InputActions& actions)
        {
            return AreFine(actions.Maps) && std::ranges::all_of(actions.Maps, [](const ActionMap& map) { return AreFine(map.Actions); });
        }
    }

    InputPage::Live::Live(const InputActions& actions, const Window& window) : Actions(actions), Service(actions, window)
    {
        std::vector<InputMap> maps;
        for (const ActionMap& map : actions.Maps)
            maps.push_back(map.Id);

        AllMaps = Service.Focus(std::move(maps));
    }

    bool InputPage::Draw(InputActions& actions, const Input& input)
    {
        if (input.WasPressed(KeyPosition::Escape))
            StopListening();

        if (const std::optional<InputDevice> used = input.GetUsedDevice(); used && *used != InputDevice::KeyboardMouse)
            m_gamepad = *used;

        if (!m_live || m_live->Actions != actions)
            m_live.emplace(actions, m_window);

        m_live->Service.BeginFrame(input, ui::input::DeltaTime());

        bool changed = false;
        std::optional<size_t> removed;
        const std::vector<std::string> names = NamesOf(actions.Maps);

        for (size_t index = 0; index < actions.Maps.size(); ++index)
        {
            const ui::IdScope scope(std::hash<AssetID>{}(actions.Maps[index].Id.Uuid));

            bool remove = false;
            changed = DrawMap(actions.Maps[index], names, remove, input) || changed;
            if (remove)
                removed = index;
        }

        if (removed)
        {
            actions.Maps.erase(actions.Maps.begin() + static_cast<std::ptrdiff_t>(*removed));
            changed = true;
        }

        ui::Separator();

        if (ui::Button("Add Map"))
        {
            actions.Maps.push_back({ .Id = { AssetID::Generate() }, .Name = FreeName("Map", names) });
            changed = true;
        }

        return changed;
    }

    bool InputPage::DrawMap(ActionMap& map, const std::vector<std::string>& mapNames, bool& remove, const Input& input)
    {
        bool changed = false;
        std::optional<size_t> removed;

        const std::vector<std::string> names = NamesOf(map.Actions);
        const std::vector<InputControl> usedTwice = input_page::UsedTwice(map);

        ui::SectionTitle(map.Name.empty() ? "Map" : map.Name);

        if (ui::props::BeginTable("##Map"))
        {
            changed = DrawName(map.Name, mapNames, remove);
            changed = ui::props::Checkbox("On at Start", map.OnAtStart) || changed;
            ui::Tooltip("Whether its actions work while nothing in the game asks for other maps");

            for (size_t index = 0; index < map.Actions.size(); ++index)
            {
                const ui::IdScope scope(std::hash<ActionID>{}(map.Actions[index].Id));

                bool removeAction = false;
                changed = DrawAction(map.Actions[index], names, usedTwice, removeAction, input) || changed;
                if (removeAction)
                    removed = index;
            }

            ui::props::EndTable();
        }

        if (removed)
        {
            map.Actions.erase(map.Actions.begin() + static_cast<std::ptrdiff_t>(*removed));
            changed = true;
        }

        ui::NextItemWidth(ui::FontSize() * 10.0f);

        if (const ui::Combo combo("##AddAction", "Add Action"); combo)
        {
            for (size_t index = 0; index < EnumNames<ActionKind>::Values.size(); ++index)
            {
                const std::string_view kind = EnumNames<ActionKind>::Values[index].Label;
                if (!ui::Selectable(kind, false))
                    continue;

                map.Actions.push_back({ .Id = ActionID::Generate(), .Name = FreeName(kind, names), .Kind = static_cast<ActionKind>(index) });
                changed = true;
            }
        }

        return changed;
    }

    bool InputPage::DrawAction(InputAction& action, const std::vector<std::string>& actionNames, const std::vector<InputControl>& usedTwice, bool& remove,
                               const Input& input)
    {
        if (!ui::props::BeginList(action.Name.empty() ? "Action" : action.Name.c_str(), std::nullopt))
            return false;

        bool changed = DrawName(action.Name, actionNames, remove);

        ui::props::Text("Kind", std::string(EnumNames<ActionKind>::Values[static_cast<size_t>(action.Kind)].Label).c_str());
        DrawValue(action);

        changed = DrawDevice(action, false, usedTwice, input) || changed;
        changed = DrawDevice(action, true, usedTwice, input) || changed;

        if (action.Kind == ActionKind::Motion)
        {
            const InputAction defaults;
            constexpr ui::props::NumberRange kSpeeds(0.0f, 10000.0f);

            changed = ui::props::Float("Mouse Speed", action.MouseSpeed, 0.005f, kSpeeds, &defaults.MouseSpeed) || changed;
            ui::Tooltip("In degrees for each pixel the mouse moves");
            changed = ui::props::Float("Stick Speed", action.StickSpeed, 1.0f, kSpeeds, &defaults.StickSpeed) || changed;
            ui::Tooltip("In degrees per second, with the stick pushed all the way");
        }

        ui::props::EndList();
        return changed;
    }

    bool InputPage::DrawDevice(InputAction& action, bool onGamepad, const std::vector<InputControl>& usedTwice, const Input& input)
    {
        const ui::IdScope scope(onGamepad ? "Gamepad" : "KeyboardMouse");
        if (!ui::props::BeginList(onGamepad ? "Gamepad" : "Keyboard and Mouse", std::nullopt))
            return false;

        bool changed = false;

        for (size_t part = 0; part < EnumNames<ActionPart>::Values.size(); ++part)
        {
            const Slot slot{ .Action = action.Id, .OnGamepad = onGamepad, .Part = static_cast<ActionPart>(part) };

            std::vector<InputControl> choices;
            for (const InputControl& control : input_actions::Controls())
            {
                if (input_actions::IsOnGamepad(control) == onGamepad && input_actions::Fits(action.Kind, { control, slot.Part }))
                    choices.push_back(control);
            }

            // This kind of action has no such part on the device
            if (choices.empty())
                continue;

            changed = DrawPart(onGamepad ? action.Gamepad : action.KeyboardMouse, slot, choices, usedTwice, input) || changed;
        }

        ui::props::EndList();
        return changed;
    }

    bool InputPage::DrawPart(std::vector<ActionBinding>& bindings, const Slot& part, const std::vector<InputControl>& choices,
                             const std::vector<InputControl>& usedTwice, const Input& input)
    {
        const std::string label(EnumNames<ActionPart>::Values[static_cast<size_t>(part.Part)].Label);
        const ui::IdScope scope(label);

        std::vector<Slot> bound;
        std::vector<InputControl> free = choices;
        for (size_t index = 0; index < bindings.size(); ++index)
        {
            if (bindings[index].Part != part.Part)
                continue;

            bound.push_back(part);
            bound.back().Index = index;
            std::erase(free, bindings[index].Control);
        }

        std::optional<InputControl> added = TakePressed(part, free, input);
        std::optional<size_t> removed;
        bool changed = false;

        const bool adding = m_listening == part;
        const float addWidth = ui::ButtonWidth("+") + ui::FrameHeight(); // with the arrow of a list
        const size_t rows = std::max<size_t>(bound.size() + (adding ? 1 : 0), 1);

        for (size_t index = 0; index < rows; ++index)
        {
            const ui::IdScope rowScope(static_cast<int>(index));

            ui::props::BeginRow(index == 0 ? label.c_str() : "");
            {
                const ui::Row row;

                // One for the part, so the rows after the first leave its place empty
                if (index == 0)
                    DrawAdd(part, free, choices, addWidth, added);
                else
                    ui::SetCursor(ui::Cursor() + glm::vec2(addWidth + ui::ItemSpacing().x, 0.0f));

                if (index < bound.size())
                {
                    changed = DrawBinding(bindings[*bound[index].Index].Control, bound[index], free, choices, removed, input) || changed;
                }
                else if (adding)
                {
                    ui::Text(ListenHint(choices), ui::TextStyle::Muted);
                }
            }
            ui::props::EndRow(false);

            if (index < bound.size() && std::ranges::contains(usedTwice, bindings[*bound[index].Index].Control))
                DrawWarning(std::format("{} is used more than once in this map", LabelOf(bindings[*bound[index].Index].Control)));
        }

        if (removed)
            bindings.erase(bindings.begin() + static_cast<std::ptrdiff_t>(*removed));
        if (added)
            bindings.push_back({ *added, part.Part });

        return changed || removed || added;
    }

    void InputPage::DrawAdd(const Slot& part, const std::vector<InputControl>& free, const std::vector<InputControl>& choices, float width,
                            std::optional<InputControl>& added)
    {
        const ui::Disabled disabled(free.empty());
        ui::NextItemWidth(width);

        if (const ui::Combo combo("##Add", "+"); combo)
        {
            if (HasChoice(choices) && ui::Selectable(std::format("{}...", ListenText(choices)), false))
                m_listening = part;

            for (const InputControl& control : free)
            {
                if (DrawChoice(control, false))
                    added = control;
            }
        }

        ui::Tooltip("Adds one more that does this");
    }

    bool InputPage::DrawBinding(InputControl& control, const Slot& slot, const std::vector<InputControl>& free, const std::vector<InputControl>& choices,
                                std::optional<size_t>& removed, const Input& input)
    {
        const InputControl before = control;

        // Its own one stays in its place in the list
        std::vector<InputControl> offered = choices;
        std::erase_if(offered, [&](const InputControl& choice) { return choice != before && !std::ranges::contains(free, choice); });

        control = TakePressed(slot, offered, input).value_or(control);

        const bool hasChoice = HasChoice(choices);
        const bool listening = m_listening == slot;

        const float listenWidth = hasChoice ? ui::ButtonWidth("Listen") + ui::ItemSpacing().x : 0.0f;
        ui::NextItemFills(listenWidth + ui::ButtonWidth(ui::icons::kRemove) + ui::ItemSpacing().x);

        {
            const ui::Disabled disabled(!hasChoice);

            if (const ui::Combo combo("##Control", listening ? ListenHint(choices) : LabelOf(control)); combo)
            {
                for (const InputControl& choice : offered)
                {
                    if (DrawChoice(choice, choice == control))
                        control = choice;
                }
            }
        }

        if (hasChoice)
        {
            if (ui::ToggleButton("Listen", listening))
                m_listening = slot;

            ui::Tooltip("Takes the next one that is pressed. Esc cancels, so Esc itself is picked from the list.");
        }

        if (ui::Button(ui::icons::kRemove))
            removed = slot.Index;

        ui::Tooltip("Remove");

        return control != before;
    }

    std::optional<InputControl> InputPage::TakePressed(const Slot& slot, const std::vector<InputControl>& choices, const Input& input)
    {
        if (m_listening != slot)
            return std::nullopt;

        const auto isChosen = [&](const InputControl& control) { return IsChosen(input, control); };

        if (const auto chosen = std::ranges::find_if(choices, isChosen); chosen != choices.end())
        {
            StopListening();
            return *chosen;
        }

        // The UI gets no clicks while the page listens, so one that can't be bound, as for a gamepad, has to end it
        const auto isClick = [&](const InputControl& control) { return std::holds_alternative<MouseButton>(control) && isChosen(control); };
        if (std::ranges::any_of(input_actions::Controls(), isClick))
            StopListening();

        return std::nullopt;
    }

    bool InputPage::DrawChoice(const InputControl& control, bool isChosen) const
    {
        // Two keys can have the same printed on them, like \ in a US layout, so the label alone doesn't tell them apart
        const std::span<const InputControl> all = input_actions::Controls();
        const ui::IdScope scope(static_cast<int>(std::ranges::find(all, control) - all.begin()));

        return ui::Selectable(LabelOf(control), isChosen);
    }

    std::string InputPage::LabelOf(const InputControl& control) const
    {
        return input_actions::Label(control, m_gamepad, m_window);
    }

    void InputPage::DrawValue(const InputAction& action) const
    {
        const InputService& service = m_live->Service;
        const auto pair = [](glm::vec2 value) { return std::format("{:.2f}, {:.2f}", value.x, value.y); };

        std::string text;
        switch (action.Kind)
        {
            case ActionKind::Button:    text = service.Held(InputButton{ action.Id }) ? "Held" : "Not held"; break;
            case ActionKind::Axis:      text = std::format("{:.2f}", service.Value(InputAxis{ action.Id })); break;
            case ActionKind::Direction: text = pair(service.Value(InputDirection{ action.Id })); break;
            case ActionKind::Motion:    text = pair(service.Value(InputMotion{ action.Id })); break;
        }

        ui::props::BeginRow("Now");
        ui::Text(text, ui::TextStyle::Muted);
        ui::props::EndRow(false);
    }
}
