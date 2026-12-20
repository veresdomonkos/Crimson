#pragma once
#include <optional>
#include <string_view>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include <crimson/scene/entity.hpp>
#include <crimson/types/field_info.hpp>
#include <crimson/types/type_info.hpp>

namespace crimson::tests
{
    // A field of a component an entity has, as its file would hold it, read through the field like any other type's, so a
    // component registered from data needs nothing of the scene's own
    inline nlohmann::ordered_json RuntimeField(Entity entity, const TypeInfo& type, std::string_view key)
    {
        const FieldInfo* field = type.FindField(key);
        REQUIRE(field);

        const ConstAnyPtr component = entity.Find(type);
        REQUIRE(component);

        const std::optional<nlohmann::ordered_json> written = field->Write(component, {});
        REQUIRE(written);
        return *written;
    }

    // Sets the field as a file would, through the entity's Patch, so it is a write the scene tells its observer of
    inline void SetRuntimeField(Entity entity, const TypeInfo& type, std::string_view key, const nlohmann::ordered_json& value)
    {
        const FieldInfo* field = type.FindField(key);
        REQUIRE(field);

        entity.Patch(type, [&](MutAnyPtr component) { REQUIRE(field->Read(value, component, FieldReadContext{})); });
    }
}
