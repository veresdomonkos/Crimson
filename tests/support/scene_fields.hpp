#pragma once
#include <string_view>
#include <variant>

#include <catch2/catch_test_macros.hpp>

#include <crimson/asset_manager/scene_data.hpp>
#include <crimson/scene/component_registry.hpp>

namespace crimson::tests
{
    // A field of one of a node's components, as a file has it or as the scene was captured
    template <typename T>
    const T& FieldOf(const ComponentRegistry& components, const SceneNode& node, std::string_view type, std::string_view key)
    {
        const SceneComponent* component = node.FindComponent(type);
        REQUIRE(component);

        const FieldValue* value = components.FieldOf(*component, key);
        REQUIRE(value);
        REQUIRE(std::holds_alternative<T>(*value));
        return std::get<T>(*value);
    }
}
