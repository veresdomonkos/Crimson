#include "crimson/editor/panels/project_settings_panel.hpp"

#include <array>
#include <format>
#include <string_view>
#include <utility>

#include <crimson/scene/project/project.hpp>

#include "crimson/editor/panels/asset_field.hpp"
#include "crimson/editor/panels/physics_page.hpp"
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
                const auto pageRow = [this](std::string_view name, Page listed)
                {
                    if (ui::ListRow(name, { .Text = name, .Selected = m_page == listed }).Clicked)
                        m_page = listed;
                };

                pageRow("Game", Page::Game);
                pageRow("Input", Page::Input);
                pageRow("Physics", Page::Physics);
            }

            table.NextColumn();

            if (const ui::Region page("##Page"); page)
            {
                const ProjectSettings& saved = m_context.Session.GetProjectSettings();
                if (m_draft && m_draft->From != saved)
                    m_draft.reset();

                ProjectSettings settings = m_draft ? m_draft->Changed : saved;
                if (DrawPage(settings))
                    m_draft = Draft{ .From = saved, .Changed = std::move(settings) };
            }
        }

        SaveDraft();
    }

    bool ProjectSettingsPanel::DrawPage(ProjectSettings& settings)
    {
        switch (m_page)
        {
            case Page::Game:    return DrawGamePage(settings);
            case Page::Input:   return DrawInputPage(settings);
            case Page::Physics: return DrawPhysicsPage(settings);
        }

        return false;
    }

    bool ProjectSettingsPanel::DrawGamePage(ProjectSettings& settings)
    {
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

        return changed;
    }

    static void DrawUnreadable(std::string_view what, const UnreadableSection& section)
    {
        ui::WrappedText(std::format("{} in {} can't be read: {}. Correct the file and open the project again.", what, Project::kFileName, section.Error),
                        ui::theme::Warning);
    }

    bool ProjectSettingsPanel::DrawInputPage(ProjectSettings& settings)
    {
        if (settings.Input)
            return m_inputPage.Draw(*settings.Input, m_input);

        DrawUnreadable("The input actions", settings.Input.error());
        return false;
    }

    bool ProjectSettingsPanel::DrawPhysicsPage(ProjectSettings& settings)
    {
        if (settings.Physics)
            return physics_page::Draw(*settings.Physics);

        DrawUnreadable("Gravity and the collision layers", settings.Physics.error());
        return false;
    }

    void ProjectSettingsPanel::SaveDraft()
    {
        if (!m_draft || ui::input::IsEditingItem())
            return;

        // A section with a name that can't be stays in the draft, and doesn't keep the others from being saved
        ProjectSettings settings = m_draft->Changed;
        if (settings.Input && !input_page::NamesAreFine(*settings.Input))
            settings.Input = m_draft->From.Input;
        if (settings.Physics && !physics_page::NamesAreFine(*settings.Physics))
            settings.Physics = m_draft->From.Physics;

        m_context.Session.SetProjectSettings(settings);

        // Also when they can't be written, which would fail again with each frame
        if (settings == m_draft->Changed || m_context.Session.GetProjectSettings() != settings)
            m_draft.reset();
        else
            m_draft->From = std::move(settings);
    }
}
