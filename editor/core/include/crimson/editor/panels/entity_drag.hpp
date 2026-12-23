#pragma once
#include <crimson/scene/entity.hpp>
#include <crimson/scene/scene.hpp>

#include "crimson/editor/panels/entity_look.hpp"
#include "crimson/editor/ui/drag_drop.hpp"

namespace crimson::editor::entity_drag
{
    // What is dragged is the handle of an entity of the open scene
    inline constexpr const char* kPayload = "CRIMSON_ENTITY";

    // Makes the last item a drag source for the entity
    inline void DragFromLastItem(const ProjectSession& session, ConstEntity entity)
    {
        ui::drag_drop::Source(kPayload, entity.GetRaw(), EntityName(session, entity));
    }

    // Whether the entity can be named by a field that asks for the component, or for any entity without one
    [[nodiscard]] inline bool Fits(ConstEntity entity, const TypeInfo* component)
    {
        return entity && (!component || entity.Has(*component));
    }

    // Makes the last item accept dropped entities that fit. Returns the entity on the frame it is dropped, and an invalid one
    // otherwise. It draws no highlight, which is DrawDropHighlight's.
    [[nodiscard]] inline ConstEntity AcceptOnLastItem(const Scene& scene, const TypeInfo* component)
    {
        const auto dropped = ui::drag_drop::Accept<entt::entity>(kPayload, [&](entt::entity handle) { return Fits(scene.GetEntity(handle), component); }, ui::drag_drop::DropLook::None);
        return dropped ? scene.GetEntity(*dropped) : ConstEntity{};
    }

    // The highlight of a drop target with rounded corners, while an entity that fits is dragged over it
    inline void DrawDropHighlight(const Scene& scene, const TypeInfo* component, const ui::Rect& rect, float rounding)
    {
        const auto dragged = ui::drag_drop::Dragged<entt::entity>(kPayload);
        if (dragged && Fits(scene.GetEntity(*dragged), component))
            ui::drag_drop::Highlight(rect, rounding);
    }
}
