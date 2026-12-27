#include "crimson/editor/gizmos/scene_gizmos.hpp"

#include <algorithm>

#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/derived_components.hpp>
#include <crimson/scene/entity.hpp>

#include "gizmos/projection.hpp"

namespace crimson::editor
{
    std::vector<GizmoType> GizmoTypes(const TypeRegistry& types, const TypePlugins& plugins)
    {
        std::vector<GizmoType> found;

        for (const TypeInfo& type : Components(types))
        {
            const TypePlugin* plugin = plugins.For(type);
            if (plugin && (plugin->HasIcon() || plugin->HasShapes()))
                found.push_back({ &type, plugin });
        }

        std::ranges::stable_sort(found, {}, [&](const GizmoType& type) { return plugins.PlaceOf(*type.Plugin); });

        return found;
    }

    static void CollectUnder(GizmoList& list, MeshEdges& edges, const Scene& scene, ConstEntity entity, bool selected,
                             const std::vector<GizmoType>& types, const GizmoSettings& settings, const GizmoScope& scope)
    {
        if (entity.Has<InactiveInHierarchyComponent>())
            return;

        selected = selected || (scope.Selected && entity.GetRaw() == scope.Selected.GetRaw());

        if (!scope.Hidden || entity.GetRaw() != scope.Hidden.GetRaw())
        {
            for (const GizmoType& type : types)
            {
                const ConstAnyPtr component = entity.Find(*type.Type);
                if (!component)
                    continue;

                const GizmoSettings::Type shown = settings.Of(type.Type->Id);
                const std::optional<GizmoIcon> icon = type.Plugin->IconOfGizmo(component);

                if (icon && shown.Icon)
                    list.Icons.push_back({ glm::vec3(entity.Get<WorldTransformComponent>().Matrix[3]), *icon, entity.GetRaw() });

                if (shown.Shapes == GizmoShapes::All || (shown.Shapes == GizmoShapes::Selected && selected))
                {
                    // What has an icon is clicked by that, as its shapes can cover much of the picture
                    Gizmos gizmos(entity, list, edges, scope.View, scope.GameAspect, !icon);
                    type.Plugin->DrawGizmos(gizmos, component);
                }
            }
        }

        for (const entt::entity child : entity.Get<RelationshipComponent>().Children)
            CollectUnder(list, edges, scene, scene.GetEntity(child), selected, types, settings, scope);
    }

    void CollectGizmos(GizmoList& list, MeshEdges& edges, const Scene& scene, const std::vector<GizmoType>& types,
                       const GizmoSettings& settings, const GizmoScope& scope)
    {
        list.Clear();
        edges.Sync();

        if (settings.Show)
            CollectUnder(list, edges, scene, scene.GetRoot(), false, types, settings, scope);
    }

    std::vector<GizmoEdit> EditGizmos(HandleState& state, std::vector<HandleMark>& marks, const std::vector<GizmoType>& types,
                                      const GizmoSettings& settings, const GizmoScope& scope, const HandleInput& input)
    {
        std::vector<GizmoEdit> edits;
        state.Begin(input);

        const ConstEntity entity = scope.Selected;
        const bool hidden = entity && scope.Hidden && entity.GetRaw() == scope.Hidden.GetRaw();

        if (settings.Show && entity && !hidden && !entity.Has<InstancedComponent>() && !entity.Has<InactiveInHierarchyComponent>())
        {
            for (const GizmoType& type : types)
            {
                const ConstAnyPtr component = entity.Find(*type.Type);
                if (!component || settings.Of(type.Type->Id).Shapes == GizmoShapes::Off)
                    continue;

                AnyValue copy = AnyValue::CopyOf(component);
                Handles handles(entity, *type.Type, state, marks);

                copy.Patch([&](MutAnyPtr changed) { type.Plugin->EditGizmos(handles, changed); });

                if (handles.Changed())
                    edits.push_back({ type.Type, std::move(copy) });
            }
        }

        state.End();
        return edits;
    }

    entt::entity gizmo_picking::Icon(const GizmoList& list, const glm::mat4& viewProj, const ui::Rect& picture, glm::vec2 mouse, float radius)
    {
        entt::entity found = entt::null;
        float nearest = 0.0f;

        for (const GizmoList::Icon& icon : list.Icons)
        {
            const std::optional<glm::vec2> screen = Project(icon.Position, viewProj, picture);
            if (!screen || glm::distance(*screen, mouse) > radius)
                continue;

            const float depth = (viewProj * glm::vec4(icon.Position, 1.0f)).z / (viewProj * glm::vec4(icon.Position, 1.0f)).w;
            if (found == entt::null || depth < nearest)
            {
                found = icon.Entity;
                nearest = depth;
            }
        }

        return found;
    }

    std::optional<gizmo_picking::Outlined> gizmo_picking::Outline(const GizmoList& list, const glm::mat4& viewProj, const ui::Rect& picture,
                                                                  glm::vec2 mouse, float radius)
    {
        std::optional<Outlined> found;
        float nearest = radius;
        const glm::mat4 clipToWorld = glm::inverse(viewProj);

        for (const GizmoList::Line& line : list.Lines)
        {
            if (!line.Clickable)
                continue;

            glm::vec4 from = viewProj * glm::vec4(line.From, 1.0f);
            glm::vec4 to = viewProj * glm::vec4(line.To, 1.0f);
            if (!ClipToNear(from, to))
                continue;

            const glm::vec2 first = ToScreen(from, picture);
            const glm::vec2 way = ToScreen(to, picture) - first;
            const float length = glm::dot(way, way);
            const float along = length > 0.0f ? glm::clamp(glm::dot(mouse - first, way) / length, 0.0f, 1.0f) : 0.0f;
            const float distance = glm::distance(mouse, first + way * along);

            if (distance > nearest)
                continue;

            // The share of the way on screen isn't the share in the world, which perspective bends
            const float inWorld = along * from.w / ((1.0f - along) * to.w + along * from.w);
            const glm::vec4 world = clipToWorld * glm::mix(from, to, inWorld);

            nearest = distance;
            found = Outlined{ line.Entity, glm::vec3(world) / world.w };
        }

        return found;
    }
}
