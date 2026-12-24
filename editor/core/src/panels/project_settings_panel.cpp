#include "crimson/editor/panels/project_settings_panel.hpp"

#include <array>
#include <format>
#include <utility>

#include <crimson/scene/project/project.hpp>

#include "crimson/editor/panels/asset_field.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/property_fields.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    bool ProjectSettingsPanel::TakeEvent(Event& event)
    {
        if (!m_inputPage.IsListening() || !IsFocused() || !IsOpen())
            return false;

        // Only presses, as what went down before still has to come up in the UI
        const EventType type = event.GetType();
        return type == EventType::KeyPress || type == EventType::TextInput || type == EventType::MouseButtonPress;
    }

    void ProjectSettingsPanel::Draw()
    {
        if (!IsFocused())
            m_inputPage.StopListening();

        const std::array columns = { ui::Column{ "Pages", ui::FontSize() * 8.0f }, ui::Column{ "Settings", 0.0f, true } };

        if (ui::Table table("##Layout", columns, { .Resizable = true, .InnerBorders = true }); table)
        {
            table.NextRow();
            table.NextColumn();

            if (const ui::Region pages("##Pages"); pages)
            {
                if (ui::Selectable("Game", m_page == Page::Game))
                    m_page = Page::Game;
                if (ui::Selectable("Input", m_page == Page::Input))
                    m_page = Page::Input;
            }

            table.NextColumn();

            if (const ui::Region page("##Page"); page)
                DrawPage();
        }

        SaveDraft();
    }

    void ProjectSettingsPanel::DrawPage()
    {
        switch (m_page)
        {
            case Page::Game:  DrawGamePage(); break;
            case Page::Input: DrawInputPage(); break;
        }
    }

    void ProjectSettingsPanel::DrawGamePage()
    {
        ProjectSettings settings = m_context.Session.GetProjectSettings();
        bool changed = false;

        ui::SectionTitle("Game");

        if (ui::props::BeginTable("##ProjectSettings"))
        {
            ui::props::BeginRow("Main Scene");
            changed = AssetField("##MainScene", m_context, settings.MainScene);
            ui::Tooltip("The scene a built game starts with");
            ui::props::ResetTarget();

            if (ui::props::EndRow(bool(settings.MainScene)))
            {
                settings.MainScene = {};
                changed = true;
            }

            ui::props::EndTable();
        }

        if (changed)
            m_context.Session.SetProjectSettings(settings);
    }

    void ProjectSettingsPanel::DrawInputPage()
    {
        const auto& saved = m_context.Session.GetProjectSettings().Input;
        if (!saved)
        {
            ui::WrappedText(std::format("The input actions in {} can't be read: {}. Correct the file and open the project again.", Project::kFileName,
                                        saved.error().Error), ui::theme::Warning);
            return;
        }

        InputActions actions = m_draft.value_or(*saved);
        if (m_inputPage.Draw(actions, m_input))
            m_draft = std::move(actions);
    }

    void ProjectSettingsPanel::SaveDraft()
    {
        if (!m_draft || ui::input::IsEditingItem() || !input_page::NamesAreFine(*m_draft))
            return;

        ProjectSettings settings = m_context.Session.GetProjectSettings();
        settings.Input = *std::exchange(m_draft, std::nullopt);
        m_context.Session.SetProjectSettings(settings);
    }
}
