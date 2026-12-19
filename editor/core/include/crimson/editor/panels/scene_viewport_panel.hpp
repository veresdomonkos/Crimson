#pragma once
#include "crimson/scene/scene_asset.hpp"
#include "crimson/renderer/camera_data.hpp"
#include "crimson/editor/editor_context.hpp"
#include "crimson/editor/scene_view.hpp"
#include "crimson/editor/ui/gizmo.hpp"
#include "crimson/editor/panels/viewport_panel.hpp"

namespace crimson::editor
{
    // The scene's view, with a gizmo on the selected entity
    class SceneViewportPanel : public ViewportPanel
    {
    public:
        SceneViewportPanel(TextureHandle texture, float aspect, EditorContext& context, SceneView& view);
    protected:
        void OnImageDrawn(glm::vec2 position, glm::vec2 size) override;
    private:
        void HandlePicking(glm::vec2 position, glm::vec2 size);
        void HandleAssetDrop(glm::vec2 position, glm::vec2 size);
        void CreateEntityFromAsset(const FieldInfo& spawn, AssetID asset, const glm::vec3& origin, const glm::vec3& direction);
        void AssignAssetToEntity(AssetID asset, const TypeInfo& type, const glm::vec3& origin, const glm::vec3& direction);

        // False when the mouse is on the bars around the image. The ray starts on the near plane, as an orthographic view
        // has no eye for it to start from.
        bool GetRayUnderMouse(glm::vec2 position, glm::vec2 size, glm::vec3& origin, glm::vec3& direction) const;
        void DrawToolbar(glm::vec2 position);
        void DrawGizmo(glm::vec2 position, glm::vec2 size);
    private:
        EditorContext& m_context;
        SceneView& m_view;

        ui::GizmoTool m_tool = ui::GizmoTool::Move;
        ui::GizmoSpace m_space = ui::GizmoSpace::Local;
    };
}
