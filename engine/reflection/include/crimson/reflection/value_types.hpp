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
#include <glm/gtc/quaternion.hpp>

#include "crimson/core/color.hpp"
#include "crimson/core/enum_names.hpp"
#include "crimson/reflection/action_id.hpp"
#include "crimson/reflection/collision_layer_id.hpp"
#include "crimson/reflection/entity_id.hpp"
#include "crimson/reflection/type_builder.hpp"

// The values that fields are made of, each with its kind. An asset's id is described with the assets.

namespace crimson
{
    inline void Describe(TypeBuilder<bool>& type) { type.Named("Bool").Is(ValueKind::Bool); }
    inline void Describe(TypeBuilder<int32_t>& type) { type.Named("Integer").Is(ValueKind::Int); }
    inline void Describe(TypeBuilder<float>& type) { type.Named("Number").Is(ValueKind::Float); }
    inline void Describe(TypeBuilder<glm::vec3>& type) { type.Named("Vector").Is(ValueKind::Vec3); }
    inline void Describe(TypeBuilder<glm::vec4>& type) { type.Named("Vector4").Is(ValueKind::Vec4); }
    inline void Describe(TypeBuilder<glm::quat>& type) { type.Named("Rotation").Is(ValueKind::Rotation); }
    inline void Describe(TypeBuilder<Color>& type) { type.Named("Color").Is(ValueKind::Color); }
    inline void Describe(TypeBuilder<std::string>& type) { type.Named("Text").Is(ValueKind::String); }
    inline void Describe(TypeBuilder<CollisionLayerID>& type) { type.Named("Collision Layer").Is(ValueKind::Layer); }

    // Any entity. One that has to have a component is described with the scene (ComponentID).
    inline void Describe(TypeBuilder<EntityID>& type)
    {
        type.Named("Entity").Is(EntityIdAccess{
            .Get = [](ConstAnyPtr value) { return value.As<EntityID>(); },
            .Set = [](MutAnyPtr value, EntityID entity) { value.As<EntityID>() = entity; } });
    }

    template <ActionKind K>
    void Describe(TypeBuilder<TypedActionID<K>>& type)
    {
        type.Named("Action").Is(ActionIdAccess{
            .Kind = K,
            .Get = [](ConstAnyPtr value) { return value.As<TypedActionID<K>>().Id; },
            .Set = [](MutAnyPtr value, ActionID action) { value.As<TypedActionID<K>>().Id = action; } });
    }

    // The names are in the order of the enum's values, which count up from 0
    template <typename E> requires std::is_enum_v<E> && requires { EnumNames<E>::Values; }
    void Describe(TypeBuilder<E>& type)
    {
        type.Named("Choice").Is(EnumAccess{
            .Names = EnumNames<E>::Values,
            .Get = [](ConstAnyPtr value) { return static_cast<size_t>(value.As<E>()); },
            .Set = [](MutAnyPtr value, size_t index) { value.As<E>() = static_cast<E>(index); } });
    }

    // Not of bools, as a std::vector<bool> has none to point at
    template <Serializable V> requires (!std::same_as<V, bool>)
    void Describe(TypeBuilder<std::vector<V>>& type)
    {
        type.Named("List").Is(ListAccess{
            .Element = &TypeOf<V>(),
            .Size = [](ConstAnyPtr list) { return list.As<std::vector<V>>().size(); },
            .At = [](ConstAnyPtr list, size_t index) { return ConstAnyPtr(&list.As<std::vector<V>>()[index]); },
            .MutableAt = [](MutAnyPtr list, size_t index) { return MutAnyPtr(&list.As<std::vector<V>>()[index]); },
            .Resize = [](MutAnyPtr list, size_t size) { list.As<std::vector<V>>().resize(size); } });
    }

    template <typename M>
    concept MapByName = std::same_as<M, std::map<std::string, typename M::mapped_type>>
        || std::same_as<M, std::unordered_map<std::string, typename M::mapped_type>>;

    template <MapByName M> requires Serializable<typename M::mapped_type>
    void Describe(TypeBuilder<M>& type)
    {
        using V = typename M::mapped_type;

        type.Named("Map").Is(MapAccess{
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
}
