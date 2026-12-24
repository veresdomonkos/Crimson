#pragma once
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <crimson/core/input.hpp>
#include <crimson/core/window.hpp>
#include <crimson/runtime/input_service.hpp>
#include <crimson/scene/project/input_actions.hpp>

namespace crimson::editor
{
    namespace input_page
    {
        // The controls that more than one binding of the map has, so that one press does two things
        [[nodiscard]] std::vector<InputControl> UsedTwice(const ActionMap& map);

        // What is wrong with a name, or empty. The names are all of its list, with itself. Scripts get a constant of the name.
        [[nodiscard]] std::string NameProblem(std::string_view name, const std::vector<std::string>& names);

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
        bool Draw(InputActions& actions, const Input& input);

        // Whether the next control that is pressed is bound, and mustn't do anything else
        [[nodiscard]] bool IsListening() const { return m_listening.has_value(); }
        void StopListening() { m_listening.reset(); }
    private:
        // What is listened for: another control for a binding, or a new binding of the part
        struct Slot
        {
            ActionID Action;
            bool OnGamepad = false;
            ActionPart Part = ActionPart::Whole;
            std::optional<size_t> Index; // among the device's bindings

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

        bool DrawMap(ActionMap& map, const std::vector<std::string>& mapNames, bool& remove, const Input& input);
        bool DrawAction(InputAction& action, const std::vector<std::string>& actionNames, const std::vector<InputControl>& usedTwice, bool& remove,
                        const Input& input);
        bool DrawDevice(InputAction& action, bool onGamepad, const std::vector<InputControl>& usedTwice, const Input& input);
        bool DrawPart(std::vector<ActionBinding>& bindings, const Slot& part, const std::vector<InputControl>& choices,
                      const std::vector<InputControl>& usedTwice, const Input& input);
        void DrawAdd(const Slot& part, const std::vector<InputControl>& free, const std::vector<InputControl>& choices, float width,
                     std::optional<InputControl>& added);
        bool DrawBinding(InputControl& control, const Slot& slot, const std::vector<InputControl>& free, const std::vector<InputControl>& choices,
                         std::optional<size_t>& removed, const Input& input);
        void DrawValue(const InputAction& action) const;

        // An entry of a list of controls. Returns whether it was picked.
        bool DrawChoice(const InputControl& control, bool isChosen) const;

        // What is printed on it, on the gamepad that was used last
        [[nodiscard]] std::string LabelOf(const InputControl& control) const;

        // What was just pressed for the slot, if the page listens for it
        std::optional<InputControl> TakePressed(const Slot& slot, const std::vector<InputControl>& choices, const Input& input);
    private:
        const Window& m_window;
        InputDevice m_gamepad = InputDevice::Xbox;

        std::optional<Slot> m_listening;
        std::optional<Live> m_live;
    };
}
