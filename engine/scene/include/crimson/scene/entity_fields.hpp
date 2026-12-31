#pragma once
#include <functional>

#include "crimson/reflection/any_ptr.hpp"
#include "crimson/reflection/entity_id.hpp"

namespace crimson
{
    // What an entity id is pointed at, when entities are copied and their ids are renewed: the entity it names now, or none
    using EntityRetarget = std::function<EntityID(EntityID)>;

    // Points the entity ids in the value, like a component, at other entities. An unset id stays.
    void RetargetEntities(MutAnyPtr value, const EntityRetarget& retarget);
}
