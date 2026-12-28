#include "crimson/editor/panels/project_settings_panel.hpp"

#include <array>
#include <format>
#include <optional>
#include <string_view>
#include <utility>

#include <crimson/scene/project/project.hpp>

#include "crimson/editor/panels/asset_field.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/pages.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    bool ProjectSettingsPanel::TakeEvent(WindowEvent& event)
    {
        if (!m_inputPage.IsListening() || !IsFocused() || !IsOpen())
            return false;

        // Only presses, as what went down before still has to come up in the UI
        const EventType type = event.GetType();
        return type == EventType::KeyPress || type == EventType::TextInput || type == EventType::MouseButtonPress;
    }

    void ProjectSettingsPanel::ShowAction(ActionID action)
    {
        Show();
        m_page = Page::Input;
        m_inputPage.Open(action);
    }

    void ProjectSettingsPanel::Draw()
    {
        if (!IsFocused())
            m_inputPage.StopListening();

        static constexpr std::array<std::string_view, 3> kPages = { "Game", "Input", "Physics" };

        if (const std::optional<size_t> picked = ui::page::Navigation(kPages, static_cast<size_t>(m_page)))
            m_page = static_cast<Page>(*picked);

        const ProjectSettings& saved = m_context.Session.GetProjectSettings();
        if (m_draft && m_draft->From != saved)
            m_draft.reset();

        ProjectSettings settings = m_draft ? m_draft->Changed : saved;
        if (DrawPage(settings))
            m_draft = Draft{ .From = saved, .Changed = std::move(settings) };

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
        const ui::page::Body body("##Game", "Game", "What a built game starts with.");
        if (!body)
            return false;

        const ui::page::Setting setting("Main Scene", "The first scene that opens");
        const bool changed = AssetField("##MainScene", m_context, settings.MainScene);
        ui::Tooltip("The scene a built game starts with");

        return changed;
    }

    static void DrawUnreadable(std::string_view what, const UnreadableSection& section)
    {
        ui::WrappedText(std::format("{} in {} can't be read: {}. Correct the file and open the project again.", what, Project::kFileName, section.Error),
                        ui::theme::Warning);
    }

    bool ProjectSettingsPanel::DrawInputPage(ProjectSettings& settings)
    {
        const ui::page::Body body("##Input", "Input", "What the player can do, and the keys for it.");
        if (!body)
            return false;

        if (settings.Input)
            return m_inputPage.Draw(*settings.Input, m_input);

        DrawUnreadable("The input actions", settings.Input.error());
        return false;
    }

    bool ProjectSettingsPanel::DrawPhysicsPage(ProjectSettings& settings)
    {
        const ui::page::Body body("##Physics", "Physics", "How things fall and what they bump into.");
        if (!body)
            return false;

        if (settings.Physics)
            return m_physicsPage.Draw(*settings.Physics);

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
