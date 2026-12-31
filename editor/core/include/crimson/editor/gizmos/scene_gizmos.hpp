#pragma once
#include <optional>
#include <vector>

#include <crimson/scene/scene.hpp>
#include <crimson/reflection/any_value.hpp>
#include <crimson/reflection/type_registry.hpp>

#include "crimson/editor/editor_settings.hpp"
#include "crimson/editor/gizmos/gizmos.hpp"
#include "crimson/editor/gizmos/handles.hpp"
#include "crimson/editor/inspector/type_plugin.hpp"

namespace crimson::editor
{
    // A component type that has gizmos, by its plugin
    struct GizmoType
    {
        const TypeInfo* Type = nullptr;
        const TypePlugin* Plugin = nullptr;
    };

    // The registered components whose plugin gives them an icon or shapes, in the plugins' order
    [[nodiscard]] std::vector<GizmoType> GizmoTypes(const TypeRegistry& types, const TypePlugins& plugins);

    // What the gizmos of a frame are collected for
    struct GizmoScope
    {
        ConstEntity Selected;
        ConstEntity Hidden; // the camera that is looked through, which draws none
        float GameAspect = 16.0f / 9.0f;
        CameraView View;   // what they are seen with
    };

    // Fills the list with what the scene's components show: the icons, and the shapes of the selected entity and what is
    // under it, or of all
    void CollectGizmos(GizmoList& list, MeshEdges& edges, const Scene& scene, const std::vector<GizmoType>& types,
                       const GizmoSettings& settings, const GizmoScope& scope);

    // A component that a handle changed, as it is to be
    struct GizmoEdit
    {
        const TypeInfo* Type = nullptr;
        AnyValue Component;
    };

    // Runs the handles of the selected entity's components, on copies, and gives those that changed. Nothing for an entity
    // that can't be changed: one inside an instance, or the camera looked through.
    [[nodiscard]] std::vector<GizmoEdit> EditGizmos(HandleState& state, std::vector<HandleMark>& marks, const std::vector<GizmoType>& types,
                                                    const GizmoSettings& settings, const GizmoScope& scope, const HandleInput& input);

    // Clicks in a list, seen with that matrix in that rect. The radius is in pixels.
    namespace gizmo_picking
    {
        // The front icon at the mouse, or null
        [[nodiscard]] entt::entity Icon(const GizmoList& list, const glm::mat4& viewProj, const ui::Rect& picture, glm::vec2 mouse, float radius);

        struct Outlined
        {
            entt::entity Entity = entt::null;
            glm::vec3 Point{ 0.0f }; // of the line, the nearest to the mouse
        };

        // The nearest clickable line at the mouse
        [[nodiscard]] std::optional<Outlined> Outline(const GizmoList& list, const glm::mat4& viewProj, const ui::Rect& picture,
                                                      glm::vec2 mouse, float radius);
    }
}
