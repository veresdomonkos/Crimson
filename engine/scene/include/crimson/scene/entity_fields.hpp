#pragma once
#include <functional>
#include <optional>
#include <span>
#include <string_view>

#include <nlohmann/json.hpp>

#include "crimson/scene/entity_id.hpp"
#include "crimson/types/type_builder.hpp"

namespace crimson
{
    class TypeRegistry;

    // What an entity id is pointed at, when entities are copied and their ids are renewed: the entity it names now, or none
    using EntityRetarget = std::function<EntityID(EntityID)>;

    // Points the entity ids that the fields' values in the target hold at other entities, a scene's entities' among them.
    // An unset id stays. Returns whether any changed.
    bool RetargetEntities(std::span<const FieldInfo> fields, MutAnyPtr target, const TypeRegistry& types, const EntityRetarget& retarget);

    // Written as its text, and left out while it is unset
    template <>
    struct TypeDescription<EntityID>
    {
        static constexpr std::string_view kId = "entity";
        static constexpr std::string_view kName = "Entity";

        static bool Read(const nlohmann::ordered_json& j, EntityID& value, const FieldReadContext&);
        static std::optional<nlohmann::ordered_json> Write(const EntityID& value, ConstAnyPtr);
    };
}
