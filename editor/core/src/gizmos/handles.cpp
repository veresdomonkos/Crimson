#include "crimson/editor/gizmos/handles.hpp"

#include <cmath>

#include "crimson/editor/ui/editor_theme.hpp"
#include "gizmos/projection.hpp"

namespace crimson::editor
{
    // What is left of the alpha of a handle on a side that faces away
    constexpr float kFarSide = 0.35f;

    // Whether the direction leads away from the camera, to the far half of a shape. By where the camera looks, not by the
    // way to the point, which would call both ends of a rim seen from behind its middle far.
    static bool LeadsAway(const glm::vec3& direction, const glm::mat4& viewProj)
    {
        const glm::mat4 clipToWorld = glm::inverse(viewProj);
        const glm::vec4 near = clipToWorld * glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
        const glm::vec4 far = clipToWorld * glm::vec4(0.0f, 0.0f, 1.0f, 1.0f);

        // With some room, for a side seen edge on not to flicker
        return glm::dot(direction, glm::normalize(glm::vec3(far) / far.w - glm::vec3(near) / near.w)) > 0.01f;
    }

    // How far along the line its point nearest the ray is, or nothing for a line that runs along the ray
    static std::optional<float> Along(const glm::vec3& point, const glm::vec3& direction, const glm::vec3& rayOrigin, const glm::vec3& rayDirection)
    {
        const glm::vec3 between = point - rayOrigin;
        const float cosine = glm::dot(direction, rayDirection);
        const float denominator = 1.0f - cosine * cosine;
        if (denominator < 1e-5f)
            return std::nullopt;

        return (cosine * glm::dot(rayDirection, between) - glm::dot(direction, between)) / denominator;
    }

    void HandleState::Begin(const HandleInput& input)
    {
        m_input = input;
        m_candidate.reset();
        m_seen = false;
    }

    void HandleState::End()
    {
        m_hovered.reset();
        if (m_candidate)
            m_hovered = m_candidate->Handle;

        // Let go, or what it was of isn't selected anymore
        if (!m_input.Down || !m_seen)
            m_dragged.reset();
    }

    std::optional<float> Handles::Point(const glm::vec3& origin, const glm::vec3& direction, float distance)
    {
        const HandleInput& input = m_state.m_input;
        const HandleState::Key key{ Entity().GetRaw(), &m_component, m_next++ };

        const glm::vec3 world = ToWorld(origin + direction * distance);
        const glm::vec3 worldDirection = glm::normalize(ToWorld(direction) - ToWorld(glm::vec3(0.0f)));
        const std::optional<glm::vec2> screen = Project(world, input.ViewProj, input.Picture);
        const float fromMouse = screen ? glm::distance(*screen, input.Mouse) : 0.0f;
        const bool under = screen && input.Hoverable && fromMouse <= input.Radius;

        if (under && !m_state.m_dragged)
        {
            const float depth = glm::distance(world, input.RayOrigin);
            const auto& best = m_state.m_candidate;

            // Of two at the same place, the nearer one
            if (!best || fromMouse < best->FromMouse - 1.0f || (fromMouse <= best->FromMouse + 1.0f && depth < best->Depth))
                m_state.m_candidate = { key, fromMouse, depth };
        }

        if (!m_state.m_dragged && input.Pressed && under && m_state.m_hovered == key)
        {
            if (const std::optional<float> grab = Along(world, worldDirection, input.RayOrigin, input.RayDirection))
            {
                m_state.m_dragged = key;
                m_state.m_grabbed = world;
                m_state.m_direction = worldDirection;
                m_state.m_grabMouse = *grab;
                m_state.m_pressed = input.Mouse;
                m_state.m_moved = false;
            }
        }

        std::optional<float> moved;
        const bool dragged = m_state.m_dragged == key;

        if (dragged)
        {
            m_state.m_seen = true;

            // Along the line as it was grabbed, as the drag can move the origin, and the handle with it
            const std::optional<float> mouse = Along(m_state.m_grabbed, m_state.m_direction, input.RayOrigin, input.RayDirection);
            if (input.Down && mouse)
            {
                float way = *mouse - m_state.m_grabMouse;
                if (input.Snap)
                    way = std::round(way / *input.Snap) * *input.Snap;

                m_state.m_moved |= input.Mouse != m_state.m_pressed && way != 0.0f;
                if (m_state.m_moved)
                {
                    const glm::vec3 target = m_state.m_grabbed + m_state.m_direction * way;
                    moved = glm::dot(target - ToWorld(origin), worldDirection);
                    m_changed = true;
                }
            }
        }

        if (screen)
        {
            const bool hot = dragged || (!m_state.m_dragged && m_state.m_hovered == key);
            const bool faint = !hot && LeadsAway(worldDirection, input.ViewProj);

            m_marks.push_back({ *screen, faint ? ui::WithAlpha(m_color, m_color.A * kFarSide) : m_color, hot });
        }

        return moved;
    }
}
