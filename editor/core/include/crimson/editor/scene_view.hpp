#pragma once
#include <crimson/renderer/camera_data.hpp>
#include <crimson/scene/entity.hpp>

namespace crimson::editor
{
    // What the Scene view is seen from: the editor camera, or a scene camera that is being looked through. The editor
    // camera is only read, so it is where it was when looking through ends.
    class SceneView
    {
    public:
        SceneView(const PerspectiveCamera& editorCamera, float aspect)
            : m_editorCamera(editorCamera), m_aspect(aspect) {}

        // Only an entity with a CameraComponent, anything else stops looking through
        void LookThrough(ConstEntity camera);
        void StopLookingThrough() { m_lookThrough = {}; }

        // Stops looking through a camera that was destroyed or lost its CameraComponent, or isn't in the scene that is shown
        void Update(const Scene& scene);

        [[nodiscard]] bool IsLookingThrough() const { return static_cast<bool>(m_lookThrough); }

        // The camera in that scene, or an invalid entity
        [[nodiscard]] ConstEntity GetLookThrough(const Scene& scene) const;

        // The camera's while looking through one, otherwise the editor camera's
        [[nodiscard]] CameraView GetView(const Scene& scene) const;
    private:
        const PerspectiveCamera& m_editorCamera;
        float m_aspect;
        EntityID m_lookThrough; // by id, as play mode shows a copy with the same ids
    };
}
