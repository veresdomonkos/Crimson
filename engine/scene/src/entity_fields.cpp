#include "crimson/scene/entity_fields.hpp"

namespace crimson
{
    bool FieldTraits<EntityID>::Read(const nlohmann::ordered_json& j, EntityID& value, const FieldReadContext&)
    {
        value = EntityID::FromString(j.get<std::string>());
        return true;
    }

    std::optional<nlohmann::ordered_json> FieldTraits<EntityID>::Write(const EntityID& value, ConstAnyPtr)
    {
        if (!value)
            return std::nullopt;

        return value.ToString();
    }
}
