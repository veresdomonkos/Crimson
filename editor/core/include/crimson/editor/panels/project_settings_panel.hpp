#pragma once
#include <optional>

#include <crimson/core/events.hpp>
#include <crimson/core/window_input.hpp>
#include <crimson/core/window.hpp>
#include <crimson/scene/project/project_settings.hpp>

#include "crimson/editor/editor_context.hpp"
#include "crimson/editor/panels/input_page.hpp"
#include "crimson/editor/panels/physics_page.hpp"
#include "crimson/editor/ui/panel.hpp"

namespace crimson::editor
{
    // The project's settings, saved in project.crimson and shared by everyone on the project, unlike the per-user
    // Preferences. Opened from Edit > Project Settings or View.
    class ProjectSettingsPanel : public ui::Panel
    {
    public:
        ProjectSettingsPanel(EditorContext& context, const WindowInput& input, const Window& window)
            : ui::Panel({ .Title = "Project Settings", .Slot = ui::DockSlot::Floating, .OpenAtStart = false, .Flush = true, .DefaultSize = { 70.0f, 55.7f },
                         .MinSize = { 56.0f, 28.0f } }),
              m_context(context), m_input(input), m_inputPage(window) {}

        // Opens the window on the Input page, with the action unfolded and scrolled to
        void ShowAction(ActionID action);

        // True for a press that the UI mustn't get, as it is being bound to an action
        bool TakeEvent(WindowEvent& event);
    protected:
        void Draw() override;
        void OnOpened() override { m_inputPage.StopListening(); }
    private:
        enum class Page { Game, Input, Physics };

        // Return whether they changed the settings
        bool DrawPage(ProjectSettings& settings);
        bool DrawGamePage(ProjectSettings& settings);
        bool DrawInputPage(ProjectSettings& settings);
        bool DrawPhysicsPage(ProjectSettings& settings);

        void SaveDraft();
    private:
        EditorContext& m_context;
        const WindowInput& m_input;

        Page m_page = Page::Game;
        InputPage m_inputPage;
        PhysicsPage m_physicsPage;

        // Settings that were changed and aren't saved yet, as each letter of a name would write the file otherwise
        struct Draft
        {
            ProjectSettings From; // the project's then. Once that has others, as after an undo, the draft is old.
            ProjectSettings Changed;
        };

        std::optional<Draft> m_draft;
    };
}
