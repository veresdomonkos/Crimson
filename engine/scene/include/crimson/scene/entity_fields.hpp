#pragma once
#include <functional>
#include <optional>
#include <string_view>

#include <nlohmann/json.hpp>

#include "crimson/scene/entity_id.hpp"
#include "crimson/types/field_builder.hpp"

namespace crimson
{
    class TypeRegistry;

    // What an entity id is pointed at, when entities are copied and their ids are renewed: the entity it names now, or none
    using EntityRetarget = std::function<EntityID(EntityID)>;

    // What a field has that holds entity ids, which is attached to it by the traits of their type
    struct EntityFieldFacet
    {
        // Points the entity ids the target's value holds at other entities, an unset id for none, and says whether any changed
        std::function<bool(MutAnyPtr target, const TypeRegistry& types, const EntityRetarget& retarget)> RetargetEntities;
    };

    template <>
    struct TypeDescription<EntityFieldFacet>
    {
        static constexpr std::string_view kId = "crimson.facet.entity_field";
        static constexpr std::string_view kName = "Entity field";
    };

    // The widget of the entity fields, which the editor adds to the ones a field is drawn with (FieldWidgets::Extensions)
    struct EntityFieldWidgets
    {
        std::function<bool(std::string_view label, EntityID& id)> Entity;
    };

    template <>
    struct TypeDescription<EntityFieldWidgets>
    {
        static constexpr std::string_view kId = "crimson.widgets.entity_field";
        static constexpr std::string_view kName = "Entity field widgets";
    };

    // Written as its text, and left out while it is unset
    template <>
    struct FieldTraits<EntityID>
    {
        using Hints = NoHints;

        static bool Read(const nlohmann::ordered_json& j, EntityID& value, const FieldReadContext&);
        static std::optional<nlohmann::ordered_json> Write(const EntityID& value, ConstAnyPtr);

        // A set id is given the entity it is retargeted to, which may be none
        template <typename T>
        static void Attach(FieldInfo& info, const FieldPath<T, EntityID>& path, const NoHints&)
        {
            info.Facets.Add<EntityFieldFacet>().RetargetEntities = [path](MutAnyPtr target, const TypeRegistry&, const EntityRetarget& retarget)
            {
                bool changed = false;

                path.ForEach(target, [&](EntityID& value, std::string_view)
                {
                    if (!value)
                        return;

                    const EntityID retargeted = retarget(value);
                    if (retargeted == value)
                        return;

                    value = retargeted;
                    changed = true;
                });

                return changed;
            };
        }

        template <typename T>
        static bool Draw(std::string_view label, EntityID& value, const HintsFor<T, EntityID>&, const T&, const EntityID&, const FieldWidgets& widgets)
        {
            const EntityFieldWidgets* entity = widgets.Extensions.template Find<EntityFieldWidgets>();
            return entity && entity->Entity && entity->Entity(label, value);
        }
    };
}
