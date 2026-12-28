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
#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/menus.hpp"
#include "crimson/editor/ui/property_fields.hpp"
#include "crimson/editor/ui/widgets.hpp"
#include "setting_names.hpp"

namespace crimson::editor
{
    constexpr std::string_view kUnsaved = "The input actions";

    // Whether the control was just pressed, or is a stick that is pushed far enough to be meant
    static bool IsChosen(const WindowInput& input, const InputControl& control)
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

    constexpr float kMotionEase = 0.1f; // seconds

    // Whether the control is being held down, as its cap shows. A mouse that was just moved counts as moving.
    static bool IsHeld(const WindowInput& input, const InputControl& control, bool mouseMoves)
    {
        return std::visit([&]<typename T>(const T& value)
        {
            if constexpr (std::is_same_v<T, KeyPosition>)
                return input.IsKeyDown(value);
            else if constexpr (std::is_same_v<T, MouseButton>)
                return input.IsMouseButtonDown(value);
            else if constexpr (std::is_same_v<T, GamepadButton>)
                return input.IsGamepadButtonDown(value);
            else if constexpr (std::is_same_v<T, MouseMove>)
                return mouseMoves;
            else
                return IsChosen(input, value);
        }, control);
    }

    static std::string_view PartLabel(ActionKind kind, ActionPart part, bool onGamepad)
    {
        if (part != ActionPart::Whole)
            return EnumNames<ActionPart>::Values[static_cast<size_t>(part)].Label;

        switch (kind)
        {
            case ActionKind::Button:    return onGamepad ? "Buttons" : "Keys";
            case ActionKind::Axis:      return "Axis";
            case ActionKind::Direction: return onGamepad ? "Stick" : "Mouse";
            case ActionKind::Motion:    return onGamepad ? "Stick" : "Mouse";
        }

        return "";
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

        bool NamesAreFine(const InputActions& actions)
        {
            return AreNamesFine(actions.Maps) && std::ranges::all_of(actions.Maps, [](const ActionMap& map) { return AreNamesFine(map.Actions); });
        }
    }

    InputPage::Live::Live(const InputActions& actions, const Window& window) : Actions(actions), Service(actions, window)
    {
        std::vector<InputMap> maps;
        for (const ActionMap& map : actions.Maps)
            maps.push_back(map.Id);

        AllMaps = Service.Focus(std::move(maps));
    }

    void InputPage::Open(ActionID action)
    {
        StopListening();

        m_open = action ? std::optional(action) : std::nullopt;
        m_scrollToOpen = m_open.has_value();
    }

    bool InputPage::Draw(InputActions& actions, const WindowInput& input)
    {
        if (input.WasPressed(KeyPosition::Escape))
            StopListening();

        if (const std::optional<InputDevice> used = input.GetUsedDevice(); used && *used != InputDevice::KeyboardMouse)
            m_gamepad = *used;

        if (!m_live || m_live->Actions != actions)
            m_live.emplace(actions, m_window);

        m_live->Service.BeginFrame(input, ui::input::DeltaTime());
        m_sinceMouseMoved = input.GetMouseDelta() != glm::vec2(0.0f) ? 0.0f : m_sinceMouseMoved + ui::input::DeltaTime();

        bool changed = false;
        std::optional<size_t> removed;
        const std::vector<std::string> names = NamesOf(actions.Maps);

        if (actions.Maps.empty())
        {
            ui::Text("No actions yet. Add a map to start with.", ui::TextStyle::Muted);
            ui::SetCursor(ui::Cursor() + glm::vec2(0.0f, ui::theme::Scaled(ui::theme::SpaceM)));
        }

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

        if (ui::Button("Add Map"))
        {
            actions.Maps.push_back({ .Id = { AssetID::Generate() }, .Name = FreeName("Map", names) });
            changed = true;
        }

        return changed;
    }

    bool InputPage::DrawMap(ActionMap& map, const std::vector<std::string>& mapNames, bool& remove, const WindowInput& input)
    {
        bool changed = false;
        std::optional<size_t> removed;

        const Map shown{ .Of = map, .ActionNames = NamesOf(map.Actions), .UsedTwice = input_page::UsedTwice(map) };

        // The action that was asked for has its map unfolded
        if (m_scrollToOpen && std::ranges::contains(map.Actions, *m_open, &InputAction::Id))
            m_folded.erase(map.Id.Uuid);

        const bool folded = m_folded.contains(map.Id.Uuid);
        const ui::page::Box box;

        {
            const ui::page::Line line("##Map", { .Rule = false });

            line.At(10.0f, 22.0f);
            if (ui::page::Fold("##Fold", !folded))
            {
                if (folded)
                    m_folded.erase(map.Id.Uuid);
                else
                    m_folded.insert(map.Id.Uuid);
            }

            line.At(31.0f, 26.0f);
            changed = ui::page::NameField("##Name", map.Name, 180.0f, ui::page::NameStyle::Heading) || changed;

            line.TextRight(71.0f, "On at start");
            line.AtRight(46.0f, 16.0f, 26.0f);
            changed = ui::Checkbox("##OnAtStart", map.OnAtStart) || changed;
            ui::Tooltip("Whether its actions work while nothing in the game asks for other maps");

            line.AtRight(8.0f, 26.0f, 26.0f);
            remove = ui::page::Remove("##RemoveMap", "Remove this map and its actions");
        }

        DrawNameProblem(map.Name, mapNames, kUnsaved);

        if (folded)
            return changed;

        for (size_t index = 0; index < map.Actions.size(); ++index)
        {
            const ui::IdScope scope(std::hash<ActionID>{}(map.Actions[index].Id));

            bool removeAction = false;
            changed = DrawAction(map.Actions[index], shown, removeAction, input) || changed;
            if (removeAction)
                removed = index;
        }

        if (ui::page::AddLine("Add Action"))
            ui::Popup::Open("##AddAction");

        if (const ui::Popup popup("##AddAction"); popup)
        {
            for (size_t index = 0; index < EnumNames<ActionKind>::Values.size(); ++index)
            {
                const std::string_view kind = EnumNames<ActionKind>::Values[index].Label;
                if (!ui::ListRow(kind, { .Text = kind }).Clicked)
                    continue;

                const ActionID added = ActionID::Generate();
                map.Actions.push_back({ .Id = added, .Name = FreeName(kind, shown.ActionNames), .Kind = static_cast<ActionKind>(index) });
                m_open = added;
                changed = true;
            }
        }

        if (removed)
        {
            map.Actions.erase(map.Actions.begin() + static_cast<std::ptrdiff_t>(*removed));
            changed = true;
        }

        return changed;
    }

    bool InputPage::DrawAction(InputAction& action, const Map& map, bool& remove, const WindowInput& input)
    {
        bool changed = false;
        const bool open = m_open == action.Id;
        const std::string_view kind = EnumNames<ActionKind>::Values[static_cast<size_t>(action.Kind)].Label;

        {
            const ui::page::Line line("##Action", { .Height = 45.0f, .Lights = true, .Open = open });

            if (open && m_scrollToOpen)
            {
                ui::ScrollHere(0.3f);
                m_scrollToOpen = false;
            }

            line.Named(38.0f, open ? std::string_view() : std::string_view(action.Name), kind);
            bool toggled = line.Clicked();

            line.At(10.0f, 22.0f);
            toggled = ui::page::Fold("##Fold", open) || toggled;

            if (open)
            {
                line.AtName(32.0f, 20.0f);
                changed = ui::page::NameField("##Name", action.Name, 180.0f, ui::page::NameStyle::Title);
            }

            // Between the name and the x
            line.At(233.0f, 20.0f);
            DrawCaps(action, map, line);

            line.AtRight(8.0f, 26.0f, 26.0f);
            remove = ui::page::Remove("##RemoveAction", "Remove this action");

            if (toggled)
            {
                m_open = open ? std::nullopt : std::optional(action.Id);
                StopListening();
            }
        }

        DrawNameProblem(action.Name, map.ActionNames, kUnsaved);

        if (open)
            changed = DrawDetail(action, map, input) || changed;

        return changed;
    }

    void InputPage::DrawCaps(const InputAction& action, const Map& map, const ui::page::Line& line) const
    {
        constexpr float kStart = 233.0f;
        const float room = ui::theme::Scaled(line.Width() - kStart - 40.0f);
        const float gap = ui::theme::Scaled(5.0f);
        std::optional<ui::Row> row(std::in_place);

        float used = 0.0f;
        int id = 0;
        std::optional<InputControl> twice;

        for (const std::vector<ActionBinding>* bindings : { &action.KeyboardMouse, &action.Gamepad })
        {
            for (const ActionBinding& binding : *bindings)
            {
                const std::string label = LabelOf(binding.Control);
                const float width = ui::page::KeyCapWidth(label);

                if (std::ranges::contains(map.UsedTwice, binding.Control) && !twice)
                    twice = binding.Control;

                used += width + gap;
                if (used > room)
                    continue;

                const ui::IdScope scope(id++);
                row->Gap(gap);
                // Part of the line, open or not: only the keys under it light up and are buttons
                ui::page::KeyCap("##Cap", label, { .Gamepad = bindings == &action.Gamepad, .Inert = true });
            }
        }

        if (!twice || m_open == action.Id)
            return;

        const std::string warning = std::format("{} is used twice", LabelOf(*twice));
        if (used + gap * 2.0f + ui::page::WarningWidth(warning) <= room)
        {
            // At a place of its own after the caps, which also is one with no cap at all
            row.reset();
            line.At(kStart + (used + gap * 2.0f) / ui::theme::Scaled(1.0f), 20.0f);
            ui::page::Warning(warning);
        }
    }

    bool InputPage::DrawDetail(InputAction& action, const Map& map, const WindowInput& input)
    {
        bool changed = false;
        ui::page::Detail detail;
        const InputAction defaults;

        for (const bool onGamepad : { false, true })
        {
            detail.Column(onGamepad ? 1 : 0);
            detail.Heading(onGamepad ? "Gamepad" : "Keyboard and Mouse", onGamepad);
            changed = DrawDevice(detail, action, onGamepad, input) || changed;

            if (action.Kind == ActionKind::Motion)
            {
                const ui::IdScope scope(onGamepad ? "Stick" : "Mouse");
                changed = (onGamepad ? DrawSpeed(detail, action.StickSpeed, defaults.StickSpeed, 1.0f, "In degrees per second, with the stick pushed all the way")
                                     : DrawSpeed(detail, action.MouseSpeed, defaults.MouseSpeed, 0.005f, "In degrees for each pixel the mouse moves"))
                          || changed;
            }

            if (onGamepad)
                continue;

            detail.EndParts();

            // What else in the map the keys of this action do
            for (const InputControl& control : map.UsedTwice)
            {
                const auto has = [&](const InputAction& other)
                {
                    return std::ranges::contains(other.KeyboardMouse, control, &ActionBinding::Control)
                        || std::ranges::contains(other.Gamepad, control, &ActionBinding::Control);
                };

                if (!has(action))
                    continue;

                const auto other = std::ranges::find_if(map.Of.Actions, [&](const InputAction& entry) { return entry.Id != action.Id && has(entry); });
                ui::page::Warning(other != map.Of.Actions.end() ? std::format("{} is also used by {}", LabelOf(control), other->Name)
                                                                : std::format("{} is used twice here", LabelOf(control)));
            }
        }

        detail.Column(2);
        DrawLive(detail, action);

        return changed;
    }

    bool InputPage::DrawDevice(ui::page::Detail& detail, InputAction& action, bool onGamepad, const WindowInput& input)
    {
        const ui::IdScope scope(onGamepad ? "Gamepad" : "KeyboardMouse");
        bool changed = false;

        // As the keys of a direction are placed
        static constexpr ActionPart kOrder[] = { ActionPart::Whole, ActionPart::Negative, ActionPart::Positive,
                                                 ActionPart::Up, ActionPart::Left, ActionPart::Down, ActionPart::Right };
        static_assert(std::size(kOrder) == EnumNames<ActionPart>::Values.size());

        for (const ActionPart part : kOrder)
        {
            const Slot slot{ .Action = action.Id, .OnGamepad = onGamepad, .Part = part };

            std::vector<InputControl> choices;
            for (const InputControl& control : input_actions::Controls())
            {
                if (input_actions::IsOnGamepad(control) == onGamepad && input_actions::Fits(action.Kind, { control, slot.Part }))
                    choices.push_back(control);
            }

            // This kind of action has no such part on the device
            if (choices.empty())
                continue;

            changed = DrawPart(detail, onGamepad ? action.Gamepad : action.KeyboardMouse, slot,
                               PartLabel(action.Kind, slot.Part, onGamepad), choices, input) || changed;
        }

        return changed;
    }

    bool InputPage::DrawPart(ui::page::Detail& detail, std::vector<ActionBinding>& bindings, const Slot& part, std::string_view label,
                             const std::vector<InputControl>& choices, const WindowInput& input)
    {
        const ui::IdScope scope(static_cast<int>(part.Part));

        std::vector<size_t> bound;
        std::vector<InputControl> free = choices;
        for (size_t index = 0; index < bindings.size(); ++index)
        {
            if (bindings[index].Part != part.Part)
                continue;

            bound.push_back(index);
            std::erase(free, bindings[index].Control);
        }

        std::optional<InputControl> added = TakePressed(part, free, input);
        std::optional<size_t> removed;

        detail.Part(label);

        for (const size_t index : bound)
        {
            const InputControl& control = bindings[index].Control;
            const std::string name = LabelOf(control);
            const ui::IdScope capScope(static_cast<int>(index));

            detail.Wrap(ui::page::KeyCapWidth(name));
            if (ui::page::KeyCap("##Binding", name, { .Gamepad = part.OnGamepad, .Down = IsHeld(input, control, m_sinceMouseMoved < kMotionEase), .Removable = true }).Clicked)
                removed = index;
        }

        if (m_listening == part)
        {
            const std::string prompt = std::format("{}...", ListenText(choices));

            detail.Wrap(ui::page::KeyCapWidth(prompt));
            ui::page::KeyCap("##Listening", prompt, { .Listening = true });
        }
        else if (!free.empty())
        {
            detail.Wrap(ui::theme::Scaled(24.0f));
            const ui::page::CapResult plus = ui::page::Plus("##Add");

            if (plus.Clicked)
            {
                if (HasChoice(choices))
                    m_listening = part;
                else
                    added = free.front();
            }

            if (plus.RightClicked)
                ui::Popup::Open("##Pick");

            ui::Tooltip(HasChoice(choices) ? "Adds what you press next, Esc cancels. Right-click picks from a list." : "Adds it");
        }

        // Also for what can't be pressed for, like Esc itself
        if (const ui::Popup popup("##Pick"); popup)
        {
            const std::span<const InputControl> all = input_actions::Controls();

            for (const InputControl& control : free)
            {
                // Two keys can have the same printed on them, like \ in a US layout, so the label alone doesn't tell them apart
                const ui::IdScope choiceScope(static_cast<int>(std::ranges::find(all, control) - all.begin()));
                const std::string name = LabelOf(control);

                if (ui::ListRow(name, { .Text = name }).Clicked)
                {
                    added = control;
                    StopListening();
                }
            }
        }

        if (removed)
            bindings.erase(bindings.begin() + static_cast<std::ptrdiff_t>(*removed));
        if (added)
            bindings.push_back({ *added, part.Part });

        return removed || added;
    }

    bool InputPage::DrawSpeed(ui::page::Detail& detail, float& speed, float defaultSpeed, float step, std::string_view tooltip)
    {
        constexpr ui::props::NumberRange kSpeeds(0.0f, 10000.0f);

        // As high as a field can be, which is a little more than the caps beside it
        detail.Part("Speed", true);
        ui::NextItemWidth(ui::theme::Scaled(90.0f));
        bool changed = ui::props::NumberField("##Speed", speed, { .Speed = step, .Range = kSpeeds, .Compact = true });
        ui::Tooltip(tooltip);

        if (const ui::ContextMenu menu("##ResetSpeed"); menu)
        {
            if (ui::MenuItem("Reset to default"))
            {
                speed = defaultSpeed;
                changed = true;
            }
        }

        return changed;
    }

    std::optional<InputControl> InputPage::TakePressed(const Slot& slot, const std::vector<InputControl>& choices, const WindowInput& input)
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

    std::string InputPage::LabelOf(const InputControl& control) const
    {
        return input_actions::Label(control, m_gamepad, m_window);
    }

    void InputPage::DrawLive(ui::page::Detail& detail, const InputAction& action)
    {
        const InputService& service = m_live->Service;
        const auto pair = [](glm::vec2 value) { return std::format("{:.2f}, {:.2f}\ntry it", value.x, value.y); };

        switch (action.Kind)
        {
            case ActionKind::Button:
            {
                const bool held = service.Held(InputButton{ action.Id });
                detail.Lamp(held, held ? "Held\ntry it" : "Not held\ntry it");
                break;
            }
            case ActionKind::Axis:
            {
                const float value = service.Value(InputAxis{ action.Id });
                detail.Stick({ value, 0.0f }, std::format("{:.2f}\ntry it", value));
                break;
            }
            case ActionKind::Direction:
            {
                const glm::vec2 value = service.Value(InputDirection{ action.Id });
                detail.Stick(value, pair(value));
                break;
            }
            case ActionKind::Motion:
            {
                const glm::vec2 value = service.Value(InputMotion{ action.Id });
                // Most of the way there after the time of the ease
                m_shownMotion += (value - m_shownMotion) * (1.0f - std::exp(-2.0f * ui::input::DeltaTime() / kMotionEase));
                if (glm::length(m_shownMotion) < 0.005f)
                    m_shownMotion = glm::vec2(0.0f);

                detail.Stick(m_shownMotion, pair(m_shownMotion));
                break;
            }
        }
    }
}
