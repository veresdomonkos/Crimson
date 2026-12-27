#pragma once
#include "crimson/scene/scene_asset.hpp"
#include "crimson/renderer/camera_data.hpp"
#include "crimson/editor/editor_context.hpp"
#include "crimson/editor/scene_view.hpp"
#include "crimson/editor/ui/gizmo.hpp"
#include "crimson/editor/panels/camera_view_panel.hpp"

namespace crimson::editor
{
    // The scene's view, with a gizmo on the selected entity
    class SceneViewportPanel : public CameraViewPanel
    {
    public:
        SceneViewportPanel(ViewTarget& target, EditorContext& context, SceneView& view);

        [[nodiscard]] ui::GizmoTool Tool() const { return m_tool; }
        void SetTool(ui::GizmoTool tool) { m_tool = tool; }
        [[nodiscard]] ui::GizmoSpace Space() const { return m_space; }
        void SetSpace(ui::GizmoSpace space) { m_space = space; }
    protected:
        void OnImageDrawn(glm::vec2 position, glm::vec2 size) override;
        void OnResized(float aspect) override { m_view.SetAspect(aspect); }
    private:
        void HandlePicking(glm::vec2 position, glm::vec2 size);
        void HandleAssetDrop(glm::vec2 position, glm::vec2 size);
        // False when the mouse is on the bars around the image. The ray starts on the near plane, as an orthographic view
        // has no eye for it to start from.
        bool GetRayUnderMouse(glm::vec2 position, glm::vec2 size, glm::vec3& origin, glm::vec3& direction) const;
        void DrawGizmo(glm::vec2 position, glm::vec2 size);
        void DrawTools(glm::vec2 position, glm::vec2 size);
    private:
        EditorContext& m_context;
        SceneView& m_view;

        ui::GizmoTool m_tool = ui::GizmoTool::Move;
        ui::GizmoSpace m_space = ui::GizmoSpace::Local;
    };
}
