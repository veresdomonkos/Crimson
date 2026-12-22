#include "crimson/scene/entity_fields.hpp"

#include "crimson/scene/scene_file.hpp"

namespace crimson
{
    void RetargetEntities(std::span<const FieldInfo> fields, MutAnyPtr target, const TypeRegistry& types, const EntityRetarget& retarget)
    {
        for (const FieldInfo& field : fields)
        {
            ForEachLeaf(field.In(target), [&](MutAnyPtr leaf, std::string_view)
            {
                if (EntityID* id = leaf.TryAs<EntityID>(); id && *id)
                    *id = retarget(*id);
                else if (SceneEntities* entities = leaf.TryAs<SceneEntities>())
                    TypeDescription<SceneEntities>::RetargetEntities(*entities, types, retarget);
            });
        }
    }

    bool TypeDescription<EntityID>::Read(const nlohmann::ordered_json& j, EntityID& value, const FieldReadContext&)
    {
        value = EntityID::FromString(j.get<std::string>());
        return true;
    }

    std::optional<nlohmann::ordered_json> TypeDescription<EntityID>::Write(const EntityID& value, ConstAnyPtr)
    {
        if (!value)
            return std::nullopt;

        return value.ToString();
    }
}
