#pragma once
#include <cmath>

#include <glm/glm.hpp>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>

#include <crimson/renderer/camera_data.hpp>

namespace crimson::editor
{
    // The camera the Scene view is flown around with. The cameras in a scene are CameraComponents.
    class EditorCamera
    {
    public:
        EditorCamera(const glm::vec3& position = glm::vec3(0.0f), float fov = 70.0f, float aspect = 16.0f / 9.0f, float near = 0.01f, float far = 1000.0f)
            : m_position(position), m_fov(fov), m_aspect(aspect), m_near(near), m_far(far), m_yaw(-90.0f), m_pitch(0.0f)
        {
            RecalculateView();
            RecalculateProj();
        }

        void Move(const glm::vec3& direction)
        {
            m_position += direction;
            RecalculateView();
        }

        void SetPosition(const glm::vec3& value)
        {
            m_position = value;
            RecalculateView();
        }

        void Rotate(float yawDelta, float pitchDelta)
        {
            m_yaw += yawDelta;
            m_pitch = glm::clamp(m_pitch + pitchDelta, -90.0f, 90.0f);
            RecalculateView();
        }

        void SetRotation(float yaw, float pitch)
        {
            m_yaw = yaw;
            m_pitch = glm::clamp(pitch, -90.0f, 90.0f);
            RecalculateView();
        }

        void LookAt(const glm::vec3& target)
        {
            glm::vec3 direction = glm::normalize(target - m_position);
            m_pitch = glm::degrees(std::asin(glm::clamp(direction.y, -1.0f, 1.0f)));
            m_yaw = glm::degrees(std::atan2(direction.z, direction.x));
            RecalculateView();
        }

        void SetAspect(float aspect)
        {
            m_aspect = aspect;
            RecalculateProj();
        }

        void SetOrthographic(bool orthographic)
        {
            m_orthographic = orthographic;
            RecalculateView();
            RecalculateProj();
        }

        // Half the view's height in world units, for when it is orthographic
        void SetOrthographicSize(float size)
        {
            m_orthographicSize = size;
            RecalculateProj();
        }

        [[nodiscard]] bool IsOrthographic() const { return m_orthographic; }
        [[nodiscard]] glm::vec3 GetPosition() const { return m_position; }
        [[nodiscard]] float GetFov() const { return m_fov; }
        [[nodiscard]] glm::vec3 GetForward() const
        {
            glm::vec3 forward;
            forward.x = std::cos(glm::radians(m_yaw)) * std::cos(glm::radians(m_pitch));
            forward.y = std::sin(glm::radians(m_pitch));
            forward.z = std::sin(glm::radians(m_yaw)) * std::cos(glm::radians(m_pitch));
            return glm::normalize(forward);
        }

        // From the yaw alone, as looking straight up or down leaves nothing to cross with the up axis
        [[nodiscard]] glm::vec3 GetRight() const
        {
            return glm::vec3(-std::sin(glm::radians(m_yaw)), 0.0f, std::cos(glm::radians(m_yaw)));
        }

        [[nodiscard]] glm::vec3 GetUp() const
        {
            return glm::normalize(glm::cross(GetRight(), GetForward()));
        }

        [[nodiscard]] float GetYaw() const { return m_yaw; }
        [[nodiscard]] float GetPitch() const { return m_pitch; }
        [[nodiscard]] glm::mat4 GetView() const { return m_view; }
        [[nodiscard]] glm::mat4 GetProjection() const { return m_proj; }
        [[nodiscard]] glm::mat4 GetViewProj() const { return m_proj * m_view; }
        [[nodiscard]] CameraView GetCameraView() const { return { m_view, m_proj, GetEye() }; }

    private:
        // Where the picture is taken from. An orthographic one looks the same from anywhere along the view, so it is taken
        // from far behind, for nothing around the camera to be cut off.
        [[nodiscard]] glm::vec3 GetEye() const { return m_orthographic ? m_position - GetForward() * m_far : m_position; }

        void RecalculateView()
        {
            m_view = glm::lookAt(m_position, m_position + GetForward(), GetUp());

            // Moved back after the turn, as turning around an eye that far away rounds enough for the picture to shake
            if (m_orthographic)
                m_view[3].z -= m_far;
        }

        void RecalculateProj()
        {
            if (m_orthographic)
            {
                // As far behind the camera as in front of it
                const float halfWidth = m_orthographicSize * m_aspect;
                m_proj = glm::orthoRH_ZO(-halfWidth, halfWidth, -m_orthographicSize, m_orthographicSize, 0.0f, m_far * 2.0f);
            }
            else
                m_proj = glm::perspectiveRH_ZO(glm::radians(m_fov), m_aspect, m_near, m_far);
        }

    private:
        glm::vec3 m_position;
        float m_fov;
        float m_aspect;
        float m_near;
        float m_far;
        float m_yaw;
        float m_pitch;
        bool m_orthographic = false;
        float m_orthographicSize = 5.0f;
        glm::mat4 m_view;
        glm::mat4 m_proj;
    };
}
