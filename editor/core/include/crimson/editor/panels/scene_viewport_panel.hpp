#pragma once
#include <optional>
#include <utility>

#include "crimson/editor/editor_context.hpp"
#include "crimson/editor/gizmos/scene_gizmos.hpp"
#include "crimson/editor/scene_view.hpp"
#include "crimson/editor/ui/gizmo.hpp"
#include "crimson/editor/panels/camera_view_panel.hpp"

namespace crimson::editor
{
    // What the left mouse button does to the selected entity: a gizmo on it, or the handles of its components' shapes
    enum class SceneTool
    {
        Move,
        Rotate,
        Scale,
        EditShape
    };

    // The scene's view, with the tool on the selected entity, and the components' gizmos
    class SceneViewportPanel : public CameraViewPanel
    {
    public:
        SceneViewportPanel(ViewTarget& target, EditorContext& context, SceneView& view);

        [[nodiscard]] SceneTool Tool() const { return m_tool; }
        void SetTool(SceneTool tool) { m_tool = tool; }
        [[nodiscard]] ui::GizmoSpace Space() const { return m_space; }
        void SetSpace(ui::GizmoSpace space) { m_space = space; }
        [[nodiscard]] const GizmoSettings& GetGizmoSettings() const { return m_gizmoSettings; }
        void SetGizmoSettings(GizmoSettings settings) { m_gizmoSettings = std::move(settings); }

        // The end of an axis that was clicked, once, for the editor camera to look from
        [[nodiscard]] std::optional<glm::vec3> TakeViewSide() { return std::exchange(m_viewSide, std::nullopt); }
        // Whether the cube between the axes or the projection under them was clicked, once
        [[nodiscard]] bool TakeProjectionToggle() { return std::exchange(m_toggleProjection, false); }

        // The components' gizmos of the scene as it is now, for them to be drawn over its picture. A click goes by what was
        // drawn last.
        [[nodiscard]] const GizmoList& CollectSceneGizmos(float gameAspect);
    protected:
        void OnImageDrawn(glm::vec2 position, glm::vec2 size) override;
        void OnResized(float aspect) override { m_view.SetAspect(aspect); }
    private:
        void HandlePicking(glm::vec2 position, glm::vec2 size);
        void HandleAssetDrop(glm::vec2 position, glm::vec2 size);
        // False when the mouse is on the bars around the image. The ray starts on the near plane, as an orthographic view
        // has no eye for it to start from.
        bool GetRayUnderMouse(glm::vec2 position, glm::vec2 size, glm::vec3& origin, glm::vec3& direction) const;
        // The same for the mouse anywhere
        void GetMouseRay(glm::vec2 position, glm::vec2 size, glm::vec3& origin, glm::vec3& direction) const;
        // The handles of the selected entity's shapes, used and drawn
        void EditWithHandles(glm::vec2 position, glm::vec2 size);
        void DrawGizmoMenu(glm::vec2 at);
        [[nodiscard]] GizmoScope Scope(float gameAspect) const;
        void DrawGizmo(glm::vec2 position, glm::vec2 size, ui::GizmoTool tool);
        void DrawAxes(glm::vec2 position, glm::vec2 size);
        void DrawTools(glm::vec2 position, glm::vec2 size);
    private:
        EditorContext& m_context;
        SceneView& m_view;

        SceneTool m_tool = SceneTool::Move;
        ui::GizmoSpace m_space = ui::GizmoSpace::Local;

        GizmoSettings m_gizmoSettings;
        GizmoList m_gizmoList;
        MeshEdges m_meshEdges;
        HandleState m_handles;
        std::optional<glm::vec3> m_viewSide;
        bool m_toggleProjection = false;
    };
}
