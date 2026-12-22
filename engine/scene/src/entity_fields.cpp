#include "crimson/scene/entity_fields.hpp"

#include "crimson/types/value_types.hpp"

namespace crimson
{
    void RetargetEntities(MutAnyPtr value, const EntityRetarget& retarget)
    {
        ForEachSingle(value, [&](MutAnyPtr single)
        {
            if (EntityID* id = single.TryAs<EntityID>(); id && *id)
                *id = retarget(*id);
        });
    }
}
