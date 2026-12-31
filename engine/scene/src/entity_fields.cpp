#include "crimson/scene/entity_fields.hpp"

#include "crimson/reflection/value_types.hpp"

namespace crimson
{
    void RetargetEntities(MutAnyPtr value, const EntityRetarget& retarget)
    {
        ForEachSingle(value, [&](MutAnyPtr single)
        {
            const TypeInfo& type = *single.Type();
            if (type.Kind != ValueKind::Entity)
                return;

            if (const EntityID id = type.EntityId.Get(single))
                type.EntityId.Set(single, retarget(id));
        });
    }
}
