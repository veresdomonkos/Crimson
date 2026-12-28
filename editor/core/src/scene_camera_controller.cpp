#include "crimson/editor/scene_camera_controller.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "crimson/editor/ui/input.hpp"

namespace crimson::editor
{
    constexpr float kLookSensitivity = 0.1f;
    constexpr float kFastMultiplier = 3.0f;
    constexpr float kMinFlySpeed = 0.1f;
    constexpr float kMaxFlySpeed = 200.0f;
    constexpr float kFlySpeedStep = 1.2f;
    constexpr float kDollyStep = 0.1f;
    constexpr float kMinDollyStep = 0.1f;
    constexpr float kZoomSensitivity = 0.005f;
    constexpr float kMinPivotDistance = 0.1f;
    constexpr float kFrameMargin = 1.2f; // around what is framed

    SceneCameraController::SceneCameraController(EditorCamera& camera, WindowInput& input, Window& window, const ViewportPanel& viewport)
        : m_camera(camera), m_input(input), m_window(window), m_viewport(viewport)
    {
        SetPivotDistance(m_pivotDistance);
    }

    void SceneCameraController::SetPivot(const glm::vec3& pivot)
    {
        SetPivotDistance(glm::length(pivot - m_camera.GetPosition()));
        m_camera.LookAt(pivot);
    }

    void SceneCameraController::Frame(const Scene& scene, ConstEntity entity, const AssetManager& assets)
    {
        constexpr float kDefaultRadius = 1.0f;

        glm::vec3 center(entity.Get<WorldTransformComponent>().Matrix[3]);
        float radius = kDefaultRadius;

        if (const std::optional<MeshBounds> bounds = scene.WorldBounds(entity, assets))
        {
            center = (bounds->Min + bounds->Max) * 0.5f;
            radius = glm::length(bounds->Max - bounds->Min) * 0.5f;
        }

        FrameSphere(center, radius);
    }

    void SceneCameraController::FrameSphere(const glm::vec3& center, float radius)
    {
        SetPivotDistance(radius * kFrameMargin / std::sin(glm::radians(m_camera.GetFov()) * 0.5f));
        m_camera.SetPosition(center - m_camera.GetForward() * m_pivotDistance);
    }

    void SceneCameraController::FrameAll(const Scene& scene, const AssetManager& assets)
    {
        m_camera.SetPosition(glm::vec3(0.0f, 3.5f, 7.0f));
        SetPivot(glm::vec3(0.0f));

        std::optional<MeshBounds> all;
        std::vector<entt::entity> entities = scene.GetRoot().Get<RelationshipComponent>().Children;

        while (!entities.empty())
        {
            const ConstEntity entity = scene.GetEntity(entities.back());
            entities.pop_back();

            const auto& children = entity.Get<RelationshipComponent>().Children;
            entities.insert(entities.end(), children.begin(), children.end());

            if (const std::optional<MeshBounds> bounds = scene.WorldBounds(entity, assets))
                all = all ? MeshBounds{ glm::min(all->Min, bounds->Min), glm::max(all->Max, bounds->Max) } : *bounds;
        }

        // Without the room that is left around one entity, as a scene mostly is flat and already looks small
        if (all)
            FrameSphere((all->Min + all->Max) * 0.5f, glm::length(all->Max - all->Min) * 0.5f / kFrameMargin);
    }

    void SceneCameraController::ViewFrom(const glm::vec3& side)
    {
        constexpr float kSameDirection = 0.99999f;
        constexpr float kQuarterTurn = 90.0f;

        const glm::vec3 pivot = m_camera.GetPosition() + m_camera.GetForward() * m_pivotDistance;
        const glm::vec3 forward = glm::dot(m_camera.GetForward(), -side) > kSameDirection ? side : -side;

        // From above and below, the picture turns no further than it takes to line up with the axes
        if (forward.y != 0.0f)
            m_camera.SetRotation(std::round(m_camera.GetYaw() / kQuarterTurn) * kQuarterTurn, forward.y * kQuarterTurn);
        else
            m_camera.SetRotation(glm::degrees(std::atan2(forward.z, forward.x)), 0.0f);

        m_camera.SetPosition(pivot - m_camera.GetForward() * m_pivotDistance);
    }

    void SceneCameraController::ToggleProjection()
    {
        m_camera.SetOrthographic(!m_camera.IsOrthographic());
    }

    CameraState SceneCameraController::State() const
    {
        return { m_camera.GetPosition(), m_camera.GetYaw(), m_camera.GetPitch(), m_pivotDistance, m_camera.IsOrthographic() };
    }

    void SceneCameraController::SetState(const CameraState& state)
    {
        m_camera.SetPosition(state.Position);
        m_camera.SetRotation(state.Yaw, state.Pitch);
        m_camera.SetOrthographic(state.Orthographic);
        SetPivotDistance(state.PivotDistance);
    }

    void SceneCameraController::Update(float deltaTime)
    {
        if (m_gesture == Gesture::None)
            BeginGesture();
        else if (!m_input.IsMouseButtonDown(m_gestureButton))
            EndGesture();

        switch (m_gesture)
        {
            case Gesture::Fly:   UpdateFly(deltaTime); break;
            case Gesture::Pan:   UpdatePan(); break;
            case Gesture::Orbit: UpdateOrbit(); break;
            case Gesture::Zoom:  UpdateZoom(); break;
            case Gesture::None:  UpdateWithoutGesture(); break;
        }
    }

    void SceneCameraController::CancelGesture()
    {
        if (m_gesture != Gesture::None)
            EndGesture();
    }

    void SceneCameraController::BeginGesture()
    {
        if (!m_viewport.IsHovered())
            return;

        const bool alt = m_input.IsKeyDown(KeyPosition::LeftAlt) || m_input.IsKeyDown(KeyPosition::RightAlt);

        const auto begin = [this](Gesture gesture, MouseButton button)
        {
            m_gesture = gesture;
            m_gestureButton = button;
            m_window.SetCursorLocked(true);
        };

        if (ui::input::MouseClicked(MouseButton::Middle))
            begin(Gesture::Pan, MouseButton::Middle);
        else if (alt && ui::input::MouseClicked(MouseButton::Left))
            begin(Gesture::Orbit, MouseButton::Left);
        else if (alt && ui::input::MouseClicked(MouseButton::Right))
            begin(Gesture::Zoom, MouseButton::Right);
        else if (ui::input::MouseClicked(MouseButton::Right))
            begin(Gesture::Fly, MouseButton::Right);
    }

    void SceneCameraController::EndGesture()
    {
        m_gesture = Gesture::None;
        m_window.SetCursorLocked(false);
    }

    void SceneCameraController::UpdateFly(float deltaTime)
    {
        const glm::vec2 mouse = m_input.GetMouseDelta();
        m_camera.Rotate(mouse.x * kLookSensitivity, -mouse.y * kLookSensitivity);

        // The wheel changes the speed while flying
        const float wheel = m_input.GetScrollDelta().y;
        if (wheel != 0.0f)
            m_flySpeed = std::clamp(m_flySpeed * std::pow(kFlySpeedStep, wheel), kMinFlySpeed, kMaxFlySpeed);

        MoveWithKeys(deltaTime);
    }

    void SceneCameraController::UpdatePan()
    {
        // Scaled so the point at the pivot's distance stays under the mouse
        const float height = std::max(m_viewport.GetImageSize().y, 1.0f);
        const float unitsPerPixel = 2.0f * m_pivotDistance * std::tan(glm::radians(m_camera.GetFov()) * 0.5f) / height;

        const glm::vec2 mouse = m_input.GetMouseDelta();
        m_camera.Move((m_camera.GetUp() * mouse.y - m_camera.GetRight() * mouse.x) * unitsPerPixel);
    }

    void SceneCameraController::UpdateOrbit()
    {
        const glm::vec3 pivot = m_camera.GetPosition() + m_camera.GetForward() * m_pivotDistance;

        const glm::vec2 mouse = m_input.GetMouseDelta();
        m_camera.Rotate(mouse.x * kLookSensitivity, -mouse.y * kLookSensitivity);

        m_camera.SetPosition(pivot - m_camera.GetForward() * m_pivotDistance);
    }

    void SceneCameraController::UpdateZoom()
    {
        const glm::vec2 mouse = m_input.GetMouseDelta();
        Dolly((mouse.x - mouse.y) * kZoomSensitivity * m_pivotDistance);
    }

    // The move keys only fly while the right mouse button is held, which leaves W, E and R for the gizmo tools
    void SceneCameraController::UpdateWithoutGesture()
    {
        const float wheel = m_input.GetScrollDelta().y;
        if (wheel == 0.0f || !m_viewport.IsHovered())
            return;

        // A part of the way to the pivot, but never so little that the camera seems stuck close to it
        Dolly(wheel * std::max(kDollyStep * m_pivotDistance, kMinDollyStep));
    }

    void SceneCameraController::MoveWithKeys(float deltaTime)
    {
        glm::vec3 direction(0.0f);

        if (m_input.IsKeyDown(KeyPosition::W) || m_input.IsKeyDown(KeyPosition::Up))    direction += m_camera.GetForward();
        if (m_input.IsKeyDown(KeyPosition::S) || m_input.IsKeyDown(KeyPosition::Down))  direction -= m_camera.GetForward();
        if (m_input.IsKeyDown(KeyPosition::D) || m_input.IsKeyDown(KeyPosition::Right)) direction += m_camera.GetRight();
        if (m_input.IsKeyDown(KeyPosition::A) || m_input.IsKeyDown(KeyPosition::Left))  direction -= m_camera.GetRight();
        if (m_input.IsKeyDown(KeyPosition::E)) direction += m_camera.GetUp();
        if (m_input.IsKeyDown(KeyPosition::Q)) direction -= m_camera.GetUp();

        // Two keys at once would otherwise add up to a faster diagonal
        if (glm::length(direction) > 0.0f)
            direction = glm::normalize(direction);

        m_camera.Move(direction * GetKeySpeed() * deltaTime);
    }

    void SceneCameraController::Dolly(float amount)
    {
        m_camera.Move(m_camera.GetForward() * amount);
        SetPivotDistance(m_pivotDistance - amount);
    }

    void SceneCameraController::SetPivotDistance(float distance)
    {
        m_pivotDistance = std::max(distance, kMinPivotDistance);

        // As much as perspective shows at the pivot
        m_camera.SetOrthographicSize(m_pivotDistance * std::tan(glm::radians(m_camera.GetFov()) * 0.5f));
    }

    float SceneCameraController::GetKeySpeed() const
    {
        const bool fast = m_input.IsKeyDown(KeyPosition::LeftShift) || m_input.IsKeyDown(KeyPosition::RightShift);
        return fast ? m_flySpeed * kFastMultiplier : m_flySpeed;
    }
}
