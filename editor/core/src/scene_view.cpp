#include "crimson/editor/scene_view.hpp"

#include <crimson/scene/scene_camera.hpp>

namespace crimson::editor
{
    void SceneView::SetAspect(float aspect)
    {
        m_aspect = aspect;
        m_editorCamera.SetAspect(aspect);
    }

    void SceneView::LookThrough(ConstEntity camera)
    {
        m_lookThrough = camera && camera.Has<CameraComponent>() ? camera.Get<IdComponent>().Id : EntityID{};
    }

    ConstEntity SceneView::GetLookThrough(const Scene& scene) const
    {
        const ConstEntity camera = scene.FindEntity(m_lookThrough);
        return camera && camera.Has<CameraComponent>() ? camera : ConstEntity{};
    }

    void SceneView::Update(const Scene& scene)
    {
        if (!GetLookThrough(scene))
            m_lookThrough = {};
    }

    CameraView SceneView::GetView(const Scene& scene) const
    {
        // Between a destroy and Update the entity may be gone, and then the editor camera is what is shown
        const ConstEntity camera = GetLookThrough(scene);
        if (!camera)
            return m_editorCamera.GetCameraView();

        return ComputeCameraView(camera.Get<CameraComponent>(), camera.Get<WorldTransformComponent>().Matrix, m_aspect);
    }
}
