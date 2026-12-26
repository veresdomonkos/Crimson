#include "crimson/editor/panels/preferences_panel.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <string>

#include <crimson/core/window.hpp>

#include "crimson/editor/file_dialog.hpp"
#include "crimson/editor/system_shell.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/menus.hpp"
#include "crimson/editor/ui/pages.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace fs = std::filesystem;

namespace crimson::editor
{
    constexpr const char* kSystemDefault = "System default";

    void PreferencesPanel::OnOpened()
    {
        m_found = script_editor::FindCodeEditors();
    }

    void PreferencesPanel::Draw()
    {
        static constexpr std::array<std::string_view, 1> kPages = { "External Tools" };
        static_cast<void>(ui::page::Navigation(kPages, 0));

        DrawExternalTools();
    }

    void PreferencesPanel::DrawExternalTools()
    {
        const ui::page::Body body("##ExternalTools", "External Tools", "Only for you, on this computer.");
        if (!body)
            return;

        const EditorSettings::ScriptEditor current = m_settings.GetScriptEditor();

        // A program that was found shows by its name, any other one by its file's
        std::string currentName = kSystemDefault;
        if (!current.Program.empty())
        {
            const auto found = std::ranges::find(m_found, current.Program, &CodeEditor::Program);
            currentName = found != m_found.end() ? found->Name : current.Program.filename().string();
        }

        bool browse = false;

        {
            const ui::page::Setting setting("Script Editor", "What shaders and code open in");

            {
                const ui::Combo combo("##ScriptEditor", currentName);

                if (combo)
                {
                    if (ui::ListRow(kSystemDefault, { .Text = kSystemDefault, .Selected = current.Program.empty() }).Clicked)
                        m_settings.SetScriptEditor({});

                    for (const CodeEditor& editor : m_found)
                    {
                        const ui::IdScope scope(PathToUtf8(editor.Program));
                        const std::string program = PathToUtf8(editor.Program);
                        if (ui::ListRow(editor.Name, { .Text = editor.Name, .Selected = editor.Program == current.Program, .Tooltip = program }).Clicked)
                            m_settings.SetScriptEditor({ .Program = editor.Program, .Arguments = editor.Arguments });
                    }

                    ui::Separator();
                    browse = ui::ListRow("Browse...", { .Text = "Browse..." }).Clicked;
                }
            }

            ui::Tooltip(current.Program.empty() ? std::string(kSystemDefault) + " is the program the system has for the file's type."
                                                : PathToUtf8(current.Program));
        }

        if (!current.Program.empty())
        {
            // What is being typed stays as it is until it's done, then it is saved
            if (!m_editingArguments)
                m_arguments = current.Arguments;

            const ui::page::Setting setting("Arguments", "$(File), $(Line) and $(ProjectPath) are filled in");
            ui::InputText("##Arguments", m_arguments);
            m_editingArguments = ui::item::Active();

            if (ui::item::DeactivatedAfterEdit())
                m_settings.SetScriptEditor({ .Program = current.Program, .Arguments = m_arguments });

            if (const ui::ContextMenu menu("##ResetArguments"); menu)
            {
                if (ui::MenuItem("Reset to default"))
                    m_settings.SetScriptEditor({ .Program = current.Program, .Arguments = script_editor::DefaultArguments(current.Program) });
            }
        }

        if (m_found.empty())
        {
            ui::Spacing();
            ui::WrappedText("No code editor was found where they are usually installed. Browse... picks any program.", ui::theme::TextMuted);
        }

        // After the combo has closed, as the picker blocks until it does
        if (browse)
        {
            const fs::path start = current.Program.empty() ? fs::path() : current.Program.parent_path();

            if (const std::optional<fs::path> picked = PickProgram(m_window, start))
                m_settings.SetScriptEditor({ .Program = *picked, .Arguments = script_editor::DefaultArguments(*picked) });
        }
    }
}
