#pragma once
#include <crimson/core/window_input.hpp>
#include <crimson/core/window.hpp>
#include <crimson/scene/entity.hpp>

#include "crimson/editor/editor_camera.hpp"
#include "crimson/editor/project_state.hpp"
#include "crimson/editor/panels/viewport_panel.hpp"

namespace crimson
{
    class AssetManager;
}

namespace crimson::editor
{
    // Moves the scene camera with controls based on Unity's scene view
    class SceneCameraController
    {
    public:
        SceneCameraController(EditorCamera& camera, WindowInput& input, Window& window, const ViewportPanel& viewport);

        // Sets the point that orbiting goes around and zooming goes towards
        void SetPivot(const glm::vec3& pivot);

        // Moves the camera so the entity fills the view
        void Frame(const Scene& scene, ConstEntity entity, const AssetManager& assets);

        // Looks at the whole scene from above and in front. An empty one is looked at from where a new one is made.
        void FrameAll(const Scene& scene, const AssetManager& assets);

        // Looks at the pivot from that side of it, the direction of either end of an axis. From the opposite side when it
        // already does, as that end is hidden behind this one.
        void ViewFrom(const glm::vec3& side);

        // Between perspective and orthographic. What is at the pivot keeps its size.
        void ToggleProjection();

        // Where the camera is, to come back to
        [[nodiscard]] CameraState State() const;
        void SetState(const CameraState& state);

        void Update(float deltaTime);

        // For when something else shows the scene: ends a running gesture, which gives the cursor back
        void CancelGesture();
    private:
        // A mouse gesture, which lasts as long as its button is held
        enum class Gesture { None, Fly, Pan, Orbit, Zoom };

        void BeginGesture();
        void EndGesture();

        void UpdateFly(float deltaTime);
        void UpdatePan();
        void UpdateOrbit();
        void UpdateZoom();
        void UpdateWithoutGesture();
        void MoveWithKeys(float deltaTime);

        // Moves along the view direction, pushing the pivot ahead when getting close to it
        void Dolly(float amount);
        void SetPivotDistance(float distance);
        [[nodiscard]] float GetKeySpeed() const;

        // Far enough back along the view for all of it to be seen
        void FrameSphere(const glm::vec3& center, float radius);
    private:
        EditorCamera& m_camera;
        WindowInput& m_input;
        Window& m_window;
        const ViewportPanel& m_viewport;

        Gesture m_gesture = Gesture::None;
        MouseButton m_gestureButton = MouseButton::Right;

        float m_pivotDistance = 5.0f;
        float m_flySpeed = 5.0f;
    };
}
