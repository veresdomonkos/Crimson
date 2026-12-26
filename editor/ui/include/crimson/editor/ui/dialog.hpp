#pragma once
#include <functional>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>

#include "crimson/editor/ui/menus.hpp"

namespace crimson::editor::ui
{
    // What a button of a dialog does, which decides where it stands and what presses it: Enter only Main, never one that
    // loses something, and Escape only Cancel
    enum class DialogRole
    {
        Main,
        Discard, // throws changes away
        Delete,
        Cancel
    };

    struct DialogButton
    {
        std::string_view Label;
        DialogRole Role = DialogRole::Main;
    };

    // A question in the middle of the window, which blocks the rest. Open while shown is true, as a Modal.
    class Dialog
    {
    public:
        Dialog(std::string_view title, std::string_view id, std::function<bool()> shown);
        ~Dialog();

        Dialog(const Dialog&) = delete;
        Dialog& operator=(const Dialog&) = delete;

        explicit operator bool() const { return static_cast<bool>(m_modal); }

        // The first one says what is asked, and the ones after it are muted
        void Paragraph(std::string_view text);

        // The field for a name, which has the keyboard when the dialog opens. While there is a problem, it says so and the
        // main button can't be pressed.
        void Name(std::string& name, std::string_view problem);

        // Last: the buttons, in the order of their roles. Returns the one that was pressed, by a click or its key.
        [[nodiscard]] std::optional<DialogRole> Buttons(std::initializer_list<DialogButton> buttons);
    private:
        Modal m_modal;
        std::string m_title;
        int m_paragraphs = 0;
        bool m_mainOff = false;
    };
}
