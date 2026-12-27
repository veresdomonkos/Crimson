#pragma once
#include <cmath>
#include <optional>
#include <vector>

#include <glm/glm.hpp>

#include "crimson/editor/gizmos/gizmos.hpp"

namespace crimson::editor
{
    // What a drag writes of a value: to the step, so it reads well, and as it was where the drag didn't reach it, which the
    // way through matrices and back only nearly gives
    [[nodiscard]] inline float Dragged(float before, float now, float step = 0.001f)
    {
        if (std::abs(now - before) < step * 0.5f)
            return before;

        const float steps = std::round(1.0f / step);
        return std::round(now * steps) / steps;
    }

    [[nodiscard]] inline glm::vec3 Dragged(const glm::vec3& before, const glm::vec3& now, float step = 0.001f)
    {
        return { Dragged(before.x, now.x, step), Dragged(before.y, now.y, step), Dragged(before.z, now.z, step) };
    }

    // What the handles of a frame are used with
    struct HandleInput
    {
        glm::mat4 ViewProj{ 1.0f };
        ui::Rect Picture;
        glm::vec2 Mouse{ 0.0f };
        glm::vec3 RayOrigin{ 0.0f }; // under the mouse, also outside the picture, where a drag goes on
        glm::vec3 RayDirection{ 0.0f, 0.0f, -1.0f };
        float Radius = 9.0f;    // how close to a handle the mouse is over it, in pixels
        bool Hoverable = false; // the mouse is over the picture and free for a handle
        bool Pressed = false;
        bool Down = false;
        std::optional<float> Snap; // the step a drag moves by
    };

    // A handle to be drawn
    struct HandleMark
    {
        glm::vec2 Position;
        ui::Color Color;
        bool Hot = false; // under the mouse, or dragged
    };

    // What is kept of the handles from one frame to the next
    class HandleState
    {
    public:
        // Around the handles of a frame
        void Begin(const HandleInput& input);
        void End();

        // The mouse is over a handle or drags one, so it is for nothing else
        [[nodiscard]] bool IsHot() const { return m_dragged.has_value() || m_hovered.has_value(); }
        [[nodiscard]] bool IsDragging() const { return m_dragged.has_value(); }
    private:
        friend class Handles;

        struct Key
        {
            entt::entity Entity = entt::null;
            const TypeInfo* Component = nullptr;
            int Index = 0; // among the component's handles

            bool operator==(const Key&) const = default;
        };

        struct Candidate
        {
            Key Handle;
            float FromMouse = 0.0f;
            float Depth = 0.0f;
        };

        std::optional<Key> m_hovered; // as the last frame found it
        std::optional<Candidate> m_candidate;
        std::optional<Key> m_dragged;
        glm::vec3 m_grabbed{ 0.0f }; // where the dragged handle was in the world when it was grabbed
        glm::vec3 m_direction{ 0.0f };
        float m_grabMouse = 0.0f; // how far along the line the mouse was then
        glm::vec2 m_pressed{ 0.0f }; // where the mouse was on screen then
        bool m_moved = false;        // the drag has left that place, so it gives values
        bool m_seen = false;      // the dragged handle was there this frame
        HandleInput m_input;
    };

    // What a plugin gives a component's handles to (TypePlugin::EditGizmos)
    class Handles : public GizmoFrame
    {
    public:
        Handles(ConstEntity entity, const TypeInfo& component, HandleState& state, std::vector<HandleMark>& marks)
            : GizmoFrame(entity), m_component(component), m_state(state), m_marks(marks) {}

        void SetColor(const ui::Color& color) { m_color = color; }

        // A handle at distance along the direction, a unit one, from the origin. While it is dragged along that line this
        // gives the new distance, and the component is to be changed to have it, which makes it an edit. Nothing until the
        // drag has moved, as the way through the world and back rounds, and a click would be an edit.
        [[nodiscard]] std::optional<float> Point(const glm::vec3& origin, const glm::vec3& direction, float distance);

        // Point gave a value, so the component was to be changed
        [[nodiscard]] bool Changed() const { return m_changed; }
    private:
        const TypeInfo& m_component;
        HandleState& m_state;
        std::vector<HandleMark>& m_marks;
        ui::Color m_color{ 1.0f, 1.0f, 1.0f, 1.0f };
        int m_next = 0;
        bool m_changed = false;
    };
}
