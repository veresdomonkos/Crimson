#pragma once
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include <crimson/core/window_input.hpp>
#include <crimson/core/window.hpp>
#include <crimson/runtime/input_service.hpp>
#include <crimson/scene/project/input_actions.hpp>

#include "crimson/editor/ui/pages.hpp"

namespace crimson::editor
{
    namespace input_page
    {
        // The controls that more than one binding of the map has, so that one press does two things
        [[nodiscard]] std::vector<InputControl> UsedTwice(const ActionMap& map);

        // Whether no name of a map or an action has a problem
        [[nodiscard]] bool NamesAreFine(const InputActions& actions);
    }

    // The page of the Project Settings that edits the project's input actions, and shows what each gives right now
    class InputPage
    {
    public:
        // The window says what its keys are called, and has to outlive the page
        explicit InputPage(const Window& window) : m_window(window) {}

        // Returns whether it changed the actions
        bool Draw(InputActions& actions, const WindowInput& input);

        // Unfolds the action and scrolls to it. None for no action.
        void Open(ActionID action);

        // Whether the next control that is pressed is bound, and mustn't do anything else
        [[nodiscard]] bool IsListening() const { return m_listening.has_value(); }
        void StopListening() { m_listening.reset(); }
    private:
        // What is listened for: a new binding of a part of an action
        struct Slot
        {
            ActionID Action;
            bool OnGamepad = false;
            ActionPart Part = ActionPart::Whole;

            bool operator==(const Slot&) const = default;
        };

        // The values of the actions as they are on the page. The running game's service can't tell them, as the game has no input
        // while this page is used.
        struct Live
        {
            Live(const InputActions& actions, const Window& window);

            InputActions Actions;
            InputService Service;
            InputFocus AllMaps;
        };

        // Where the page was drawn: the map an action is in, and what the warnings are about
        struct Map
        {
            const ActionMap& Of;
            std::vector<std::string> ActionNames;
            std::vector<InputControl> UsedTwice;
        };

        bool DrawMap(ActionMap& map, const std::vector<std::string>& mapNames, bool& remove, const WindowInput& input);
        bool DrawAction(InputAction& action, const Map& map, bool& remove, const WindowInput& input);
        void DrawCaps(const InputAction& action, const Map& map, const ui::page::Line& line) const;
        bool DrawDetail(InputAction& action, const Map& map, const WindowInput& input);
        bool DrawDevice(ui::page::Detail& detail, InputAction& action, bool onGamepad, const WindowInput& input);
        bool DrawPart(ui::page::Detail& detail, std::vector<ActionBinding>& bindings, const Slot& part, std::string_view label,
                      const std::vector<InputControl>& choices, const WindowInput& input);
        bool DrawSpeed(ui::page::Detail& detail, float& speed, float defaultSpeed, float step, std::string_view tooltip);
        void DrawLive(ui::page::Detail& detail, const InputAction& action);

        // What is printed on it, on the gamepad that was used last
        [[nodiscard]] std::string LabelOf(const InputControl& control) const;

        // What was just pressed for the slot, if the page listens for it
        std::optional<InputControl> TakePressed(const Slot& slot, const std::vector<InputControl>& choices, const WindowInput& input);
    private:
        const Window& m_window;
        InputDevice m_gamepad = InputDevice::Xbox;

        // The mouse reports its moves in some frames only, so what the page shows of it is eased over a moment
        float m_sinceMouseMoved = 1.0f; // seconds
        glm::vec2 m_shownMotion{ 0.0f };

        std::optional<Slot> m_listening;
        std::optional<Live> m_live;

        std::unordered_set<AssetID> m_folded; // the maps
        std::optional<ActionID> m_open;       // the action whose details are out, one at a time
        bool m_scrollToOpen = false;
    };
}
