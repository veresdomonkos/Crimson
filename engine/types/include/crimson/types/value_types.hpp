#pragma once
#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

#include "crimson/core/color.hpp"
#include "crimson/core/enum_names.hpp"
#include "crimson/types/entity_id.hpp"
#include "crimson/types/type_info.hpp"

// The value types every library's fields use, each with its kind

namespace crimson
{
    template <>
    struct TypeDescription<bool>
    {
        static constexpr std::string_view kId = "bool";
        static constexpr std::string_view kName = "Bool";
        static constexpr ValueKind kKind = ValueKind::Bool;
    };

    template <>
    struct TypeDescription<int32_t>
    {
        static constexpr std::string_view kId = "int";
        static constexpr std::string_view kName = "Integer";
        static constexpr ValueKind kKind = ValueKind::Int;
    };

    template <>
    struct TypeDescription<float>
    {
        static constexpr std::string_view kId = "float";
        static constexpr std::string_view kName = "Number";
        static constexpr ValueKind kKind = ValueKind::Float;
    };

    template <>
    struct TypeDescription<glm::vec3>
    {
        static constexpr std::string_view kId = "vec3";
        static constexpr std::string_view kName = "Vector";
        static constexpr ValueKind kKind = ValueKind::Vec3;
    };

    template <>
    struct TypeDescription<glm::vec4>
    {
        static constexpr std::string_view kId = "vec4";
        static constexpr std::string_view kName = "Vector4";
        static constexpr ValueKind kKind = ValueKind::Vec4;
    };

    template <>
    struct TypeDescription<Color>
    {
        static constexpr std::string_view kId = "color";
        static constexpr std::string_view kName = "Color";
        static constexpr ValueKind kKind = ValueKind::Color;
    };

    template <>
    struct TypeDescription<std::string>
    {
        static constexpr std::string_view kId = "string";
        static constexpr std::string_view kName = "Text";
        static constexpr ValueKind kKind = ValueKind::String;
    };

    template <>
    struct TypeDescription<EntityID>
    {
        static constexpr std::string_view kId = "entity";
        static constexpr std::string_view kName = "Entity";
        static constexpr ValueKind kKind = ValueKind::Entity;
    };

    // The names are in the order of the enum's values, which count up from 0
    template <typename E> requires std::is_enum_v<E> && requires { EnumNames<E>::Values; }
    struct TypeDescription<E>
    {
        static constexpr std::string_view kId = "enum";
        static constexpr std::string_view kName = "Choice";
        static constexpr ValueKind kKind = ValueKind::Enum;

        static void Describe(TypeBuilder<E>& type)
        {
            type.With(EnumAccess{
                .Names = EnumNames<E>::Values,
                .Get = [](ConstAnyPtr value) { return static_cast<size_t>(value.As<E>()); },
                .Set = [](MutAnyPtr value, size_t index) { value.As<E>() = static_cast<E>(index); } });
        }
    };

    // Not of bools, as a std::vector<bool> has none to point at
    template <FieldValue V> requires (!std::same_as<V, bool>)
    struct TypeDescription<std::vector<V>>
    {
        static constexpr std::string_view kId = "list";
        static constexpr std::string_view kName = "List";
        static constexpr ValueKind kKind = ValueKind::List;

        static void Describe(TypeBuilder<std::vector<V>>& type)
        {
            type.With(ListAccess{
                .Element = &TypeOf<V>(),
                .Size = [](ConstAnyPtr list) { return list.As<std::vector<V>>().size(); },
                .At = [](ConstAnyPtr list, size_t index) { return ConstAnyPtr(&list.As<std::vector<V>>()[index]); },
                .MutableAt = [](MutAnyPtr list, size_t index) { return MutAnyPtr(&list.As<std::vector<V>>()[index]); },
                .Resize = [](MutAnyPtr list, size_t size) { list.As<std::vector<V>>().resize(size); } });
        }
    };

    template <typename M>
    concept MapByName = std::same_as<M, std::map<std::string, typename M::mapped_type>>
        || std::same_as<M, std::unordered_map<std::string, typename M::mapped_type>>;

    template <MapByName M> requires FieldValue<typename M::mapped_type>
    struct TypeDescription<M>
    {
        static constexpr std::string_view kId = "map";
        static constexpr std::string_view kName = "Map";
        static constexpr ValueKind kKind = ValueKind::Map;

        static void Describe(TypeBuilder<M>& type)
        {
            using V = typename M::mapped_type;

            type.With(MapAccess{
                .Element = &TypeOf<V>(),
                .Keys = [](ConstAnyPtr map)
                {
                    std::vector<std::string> keys;
                    for (const auto& [key, element] : map.As<M>())
                        keys.push_back(key);

                    std::ranges::sort(keys);
                    return keys;
                },
                .Find = [](ConstAnyPtr map, const std::string& key)
                {
                    const M& elements = map.As<M>();
                    const auto found = elements.find(key);
                    return found != elements.end() ? ConstAnyPtr(&found->second) : ConstAnyPtr();
                },
                .Insert = [](MutAnyPtr map, const std::string& key) { return MutAnyPtr(&map.As<M>()[key]); },
                .Erase = [](MutAnyPtr map, const std::string& key) { map.As<M>().erase(key); } });
        }
    };
}

#include "crimson/types/type_builder.hpp"
