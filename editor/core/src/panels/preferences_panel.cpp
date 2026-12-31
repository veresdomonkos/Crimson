#include "crimson/editor/panels/preferences_panel.hpp"

#include <algorithm>
#include <array>
#include <format>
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
        static constexpr std::array<std::string_view, 2> kPages = { "General", "External Tools" };

        if (const std::optional<size_t> picked = ui::page::Navigation(kPages, static_cast<size_t>(m_page)))
            m_page = static_cast<Page>(*picked);

        switch (m_page)
        {
            case Page::General:       DrawGeneral(); break;
            case Page::ExternalTools: DrawExternalTools(); break;
        }
    }

    static std::string ScaleName(int percent)
    {
        return percent > 0 ? std::format("{}%", percent) : "Auto";
    }

    void PreferencesPanel::DrawGeneral()
    {
        const ui::page::Body body("##General", "General", "Only for you, on this computer.");
        if (!body)
            return;

        {
            const int current = m_settings.GetUiScale();
            const ui::page::Setting setting("UI Scale", "Auto goes by the screen's height");

            {
                const ui::Combo combo("##UiScale", ScaleName(current));

                if (combo)
                {
                    for (const int percent : ui_scale::kChoices)
                    {
                        const std::string name = ScaleName(percent);
                        if (ui::ListRow(name, { .Text = name, .Selected = percent == current }).Clicked)
                            m_settings.SetUiScale(percent);
                    }
                }
            }

            ui::Tooltip("How big the editor is drawn. Auto is 100% below a screen height of 1600, 125% from there, and 150% from 2160.");
        }

        {
            const ui::page::Setting setting("VSync", "");
            bool vsync = m_settings.GetVSync();
            if (ui::Checkbox("##VSync", vsync))
                m_settings.SetVSync(vsync);
        }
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
