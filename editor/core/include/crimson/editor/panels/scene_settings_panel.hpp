#pragma once

#include "crimson/editor/editor_context.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/panel.hpp"

namespace crimson::editor
{
    // What is saved with the scene apart from its entities: its ambient light, main camera and post-processing
    class SceneSettingsPanel : public ui::Panel
    {
    public:
        explicit SceneSettingsPanel(EditorContext& context)
            : ui::Panel({ .Title = "Scene Settings", .Icon = ui::icons::kScene, .Slot = ui::DockSlot::RightBottom, .TabOrder = 2, .DefaultSize = { 15.0f, 0.0f } }),
              m_context(context) {}
    protected:
        void Draw() override;
    private:
        // Each edits the copy of the settings that Draw writes back if it changed
        void DrawMainCamera(SceneSettings& settings);
        void DrawPostProcessing(SceneEnvironment& environment);
    private:
        EditorContext& m_context;
    };
}
