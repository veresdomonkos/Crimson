#pragma once
#include <crimson/renderer/camera_data.hpp>
#include <crimson/scene/entity.hpp>

#include "crimson/editor/editor_camera.hpp"

namespace crimson::editor
{
    // What the Scene view is seen from: the editor camera, or a scene camera that is being looked through. Only the editor
    // camera's aspect is set here, so it is where it was when looking through ends.
    class SceneView
    {
    public:
        SceneView(EditorCamera& editorCamera, float aspect)
            : m_editorCamera(editorCamera), m_aspect(aspect) {}

        // Of the picture, which both cameras fill
        void SetAspect(float aspect);

        // Only an entity with a CameraComponent, anything else stops looking through
        void LookThrough(ConstEntity camera);
        void StopLookingThrough() { m_lookThrough = {}; }

        // Stops looking through a camera that was destroyed or lost its CameraComponent, or isn't in the scene that is shown
        void Update(const Scene& scene);

        // The camera that is looked through, as it is in that scene, or an invalid entity
        [[nodiscard]] ConstEntity GetLookThrough(const Scene& scene) const;

        // The camera's while looking through one, otherwise the editor camera's
        [[nodiscard]] CameraView GetView(const Scene& scene) const;
    private:
        EditorCamera& m_editorCamera;
        float m_aspect;
        EntityID m_lookThrough; // by id, as play mode shows a copy with the same ids
    };
}
