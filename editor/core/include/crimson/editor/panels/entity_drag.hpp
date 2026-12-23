#pragma once
#include <crimson/scene/entity.hpp>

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
}
