#include "crimson/editor/scene_view.hpp"

#include <crimson/scene/scene_camera.hpp>

namespace crimson::editor
{
    // The scene is where the entity has to be, which is told without looking at the entity, as it can be in a scene that went
    bool SceneView::CanLookThrough(Entity entity, Scene& scene)
    {
        return entity.GetEntities() == &scene.Entities() && entity && entity.HasComponent<CameraComponent>();
    }

    void SceneView::LookThrough(Entity camera)
    {
        // Only an entity that exists, which is of the scene that is shown, as it is looked at now
        m_lookThrough = camera && camera.HasComponent<CameraComponent>() ? camera : Entity{};
    }

    void SceneView::Update(Scene& scene)
    {
        if (!CanLookThrough(m_lookThrough, scene))
            m_lookThrough = {};
    }

    CameraView SceneView::GetView(Scene& scene) const
    {
        // Between a destroy and Update the entity may be gone, and then the editor camera is what is shown
        if (!CanLookThrough(m_lookThrough, scene))
            return m_editorCamera.GetCameraView();

        return ComputeCameraView(m_lookThrough.GetComponent<CameraComponent>(), scene.ComputeWorldMatrix(m_lookThrough), m_aspect);
    }
}
