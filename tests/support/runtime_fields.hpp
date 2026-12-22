#pragma once
#include <string_view>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include <crimson/scene/entity.hpp>
#include <crimson/types/type_info.hpp>

namespace crimson::tests
{
    // The value of a field of a component an entity has, reached through the field like any other type's, so a component
    // registered from data needs nothing of the scene's own
    template <typename V>
    const V& RuntimeField(Entity entity, const TypeInfo& type, std::string_view key)
    {
        const FieldInfo* field = type.FindField(key);
        REQUIRE(field);

        const V* value = field->In(entity.Find(type)).TryAs<V>();
        REQUIRE(value);
        return *value;
    }

    // Sets it through the entity's Patch, so it is a write the scene tells its observer of
    template <typename V>
    void SetRuntimeField(Entity entity, const TypeInfo& type, std::string_view key, V value)
    {
        const FieldInfo* field = type.FindField(key);
        REQUIRE(field);

        entity.Patch(type, [&](MutAnyPtr component) { field->In(component).As<V>() = std::move(value); });
    }
}
