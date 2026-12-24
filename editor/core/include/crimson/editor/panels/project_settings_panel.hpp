#pragma once
#include <optional>

#include <crimson/core/events.hpp>
#include <crimson/core/input.hpp>
#include <crimson/core/window.hpp>
#include <crimson/scene/project/input_actions.hpp>

#include "crimson/editor/editor_context.hpp"
#include "crimson/editor/panels/input_page.hpp"
#include "crimson/editor/ui/panel.hpp"

namespace crimson::editor
{
    // The project's settings, saved in project.crimson and shared by everyone on the project, unlike the per-user
    // Preferences. Opened from Edit > Project Settings or View.
    class ProjectSettingsPanel : public ui::Panel
    {
    public:
        ProjectSettingsPanel(EditorContext& context, const Input& input, const Window& window)
            : ui::Panel({ .Title = "Project Settings", .Slot = ui::DockSlot::Floating, .OpenAtStart = false, .DefaultSize = { 52.0f, 36.0f } }),
              m_context(context), m_input(input), m_inputPage(window) {}

        // True for a press that the UI mustn't get, as it is being bound to an action
        bool TakeEvent(Event& event);
    protected:
        void Draw() override;
        void OnOpened() override { m_inputPage.StopListening(); }
    private:
        enum class Page { Game, Input };

        void DrawPage();
        void DrawGamePage();
        void DrawInputPage();
        void SaveDraft();
    private:
        EditorContext& m_context;
        const Input& m_input;

        Page m_page = Page::Game;
        InputPage m_inputPage;

        // The input actions that were changed and aren't saved yet, as each letter of a name would write the file otherwise
        std::optional<InputActions> m_draft;
    };
}
