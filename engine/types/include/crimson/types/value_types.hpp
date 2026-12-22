#pragma once
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <glm/glm.hpp>
#include <nlohmann/json.hpp>

#include "crimson/core/color.hpp"
#include "crimson/core/enum_names.hpp"
#include "crimson/core/log.hpp"
#include "crimson/types/type_info.hpp"

// The value types every library's fields use, and the facets that say a type holds other values

namespace crimson
{
    // The hints a field's value type takes, which are the value's own, so hints for another type don't compile. A field
    // of a type with nothing to hint takes NoHints, which an empty { } is.
    struct NoHints {};

    // For a number, or each of a vector's: what it can be, and how fast it changes when dragged
    struct NumberHints
    {
        std::optional<std::pair<float, float>> Range;
        float Speed = 0.01f;
    };

    // For a vector, the same, and whether the Inspector offers to change it along all axes together, like a scale
    struct Vec3Hints
    {
        std::optional<std::pair<float, float>> Range;
        float Speed = 0.01f;
        bool Uniform = false;
    };

    namespace detail
    {
        template <typename V>
        struct HintsOfImpl
        {
            using Type = NoHints;
        };

        template <typename V> requires requires { typename TypeDescription<V>::Hints; }
        struct HintsOfImpl<V>
        {
            using Type = typename TypeDescription<V>::Hints;
        };
    }

    // The hints of a field of type V: what its description names, and a list's are its elements'
    template <typename V>
    using HintsOf = typename detail::HintsOfImpl<V>::Type;

    // A list, whose elements are reached by their index
    struct ListFacet
    {
        const TypeInfo* Element = nullptr;
        std::size_t (*Size)(ConstAnyPtr list) = nullptr;
        ConstAnyPtr (*At)(ConstAnyPtr list, std::size_t index) = nullptr;
        void (*Resize)(MutAnyPtr list, std::size_t size) = nullptr;

        // An element of a list that can be changed
        [[nodiscard]] MutAnyPtr MutableAt(MutAnyPtr list, std::size_t index) const { return ErasedAccess::Writable(At(list, index)); }
    };

    // A map of values by name
    struct MapFacet
    {
        const TypeInfo* Element = nullptr;
        std::vector<std::string> (*Keys)(ConstAnyPtr map) = nullptr;
        ConstAnyPtr (*Find)(ConstAnyPtr map, const std::string& key) = nullptr; // empty for a key that isn't there
        void (*Insert)(MutAnyPtr map, const std::string& key, ConstAnyPtr element) = nullptr; // or replaces what is there
        void (*Erase)(MutAnyPtr map, const std::string& key) = nullptr;
    };

    // An enum, whose value is its index among the names
    struct EnumFacet
    {
        std::span<const EnumName> Names;
        std::size_t (*Get)(ConstAnyPtr value) = nullptr;
        void (*Set)(MutAnyPtr value, std::size_t index) = nullptr;
    };

    // Visits the values that the value holds in lists and maps, however deep, or the value itself if it is neither. The
    // place is the key of the map a value is in, and empty outside one.
    void ForEachLeaf(ConstAnyPtr value, const std::function<void(ConstAnyPtr leaf, std::string_view place)>& visit);
    void ForEachLeaf(MutAnyPtr value, const std::function<void(MutAnyPtr leaf, std::string_view place)>& visit);

    // The same on the JSON of a value of the type, which is a place of the same shape as the value. A list or map that is
    // of another JSON type has nothing in it.
    void ForEachJsonLeaf(const TypeInfo& type, nlohmann::ordered_json& value,
                         const std::function<void(const TypeInfo& leaf, nlohmann::ordered_json& json, std::string_view place)>& visit);

    // The type of the values that a value of the type holds in lists and maps, or the type itself if it is neither
    [[nodiscard]] const TypeInfo& LeafOf(const TypeInfo& type);

    // Where the text of a number comes from, as the shortest one that reads back the same, for every field that is written
    // as a number to have the same text
    [[nodiscard]] double ShortNumber(float value);

    // The facet of a list type, a vector of V
    template <typename V>
    ListFacet MakeListFacet()
    {
        return ListFacet{
            .Element = &TypeOf<V>(),
            .Size = [](ConstAnyPtr list) { return list.As<std::vector<V>>().size(); },
            .At = [](ConstAnyPtr list, std::size_t index) { return ConstAnyPtr(&list.As<std::vector<V>>()[index]); },
            .Resize = [](MutAnyPtr list, std::size_t size) { list.As<std::vector<V>>().resize(size); } };
    }

    // The facet of the map that the accessor gives in a T, which is the T itself for a map
    template <typename T, auto Map = std::identity{}>
        requires std::equality_comparable<typename std::remove_cvref_t<std::invoke_result_t<decltype(Map), T&>>::mapped_type>
    MapFacet MakeMapFacet()
    {
        using V = typename std::remove_cvref_t<std::invoke_result_t<decltype(Map), T&>>::mapped_type;

        return MapFacet{
            .Element = &TypeOf<V>(),
            .Keys = [](ConstAnyPtr value)
            {
                std::vector<std::string> keys;
                for (const auto& [key, element] : std::invoke(Map, value.As<T>()))
                    keys.push_back(key);

                return keys;
            },
            .Find = [](ConstAnyPtr value, const std::string& key) -> ConstAnyPtr
            {
                const auto& map = std::invoke(Map, value.As<T>());
                const auto found = map.find(key);
                return found != map.end() ? ConstAnyPtr(&found->second) : ConstAnyPtr();
            },
            .Insert = [](MutAnyPtr value, const std::string& key, ConstAnyPtr element) { std::invoke(Map, value.As<T>()).insert_or_assign(key, element.As<V>()); },
            .Erase = [](MutAnyPtr value, const std::string& key) { std::invoke(Map, value.As<T>()).erase(key); } };
    }

    template <>
    struct TypeDescription<bool>
    {
        static constexpr std::string_view kId = "bool";
        static constexpr std::string_view kName = "Bool";

        static bool Read(const nlohmann::ordered_json& j, bool& value, const FieldReadContext&);
        static std::optional<nlohmann::ordered_json> Write(const bool& value, ConstAnyPtr);
    };

    template <>
    struct TypeDescription<int32_t>
    {
        static constexpr std::string_view kId = "int";
        static constexpr std::string_view kName = "Integer";
        using Hints = NumberHints;

        static bool Read(const nlohmann::ordered_json& j, int32_t& value, const FieldReadContext&);
        static std::optional<nlohmann::ordered_json> Write(const int32_t& value, ConstAnyPtr);
    };

    // Written as the shortest number that reads back the same
    template <>
    struct TypeDescription<float>
    {
        static constexpr std::string_view kId = "float";
        static constexpr std::string_view kName = "Number";
        using Hints = NumberHints;

        static bool Read(const nlohmann::ordered_json& j, float& value, const FieldReadContext&);
        static std::optional<nlohmann::ordered_json> Write(const float& value, ConstAnyPtr);
    };

    template <>
    struct TypeDescription<glm::vec3>
    {
        static constexpr std::string_view kId = "vec3";
        static constexpr std::string_view kName = "Vector";
        using Hints = Vec3Hints;

        static bool Read(const nlohmann::ordered_json& j, glm::vec3& value, const FieldReadContext&);
        static std::optional<nlohmann::ordered_json> Write(const glm::vec3& value, ConstAnyPtr);
    };

    // Written as its four numbers, and no other count is read
    template <>
    struct TypeDescription<glm::vec4>
    {
        static constexpr std::string_view kId = "vec4";
        static constexpr std::string_view kName = "Vector4";
        using Hints = NumberHints;

        static bool Read(const nlohmann::ordered_json& j, glm::vec4& value, const FieldReadContext& context);
        static std::optional<nlohmann::ordered_json> Write(const glm::vec4& value, ConstAnyPtr);
    };

    template <>
    struct TypeDescription<std::string>
    {
        static constexpr std::string_view kId = "string";
        static constexpr std::string_view kName = "Text";

        static bool Read(const nlohmann::ordered_json& j, std::string& value, const FieldReadContext&);
        static std::optional<nlohmann::ordered_json> Write(const std::string& value, ConstAnyPtr);
    };

    // Written as its three components, like a vector
    template <>
    struct TypeDescription<Color>
    {
        static constexpr std::string_view kId = "color";
        static constexpr std::string_view kName = "Color";

        static bool Read(const nlohmann::ordered_json& j, Color& value, const FieldReadContext&);
        static std::optional<nlohmann::ordered_json> Write(const Color& value, ConstAnyPtr);
    };

    // Written as its key, in the order of the enum's values, which count up from 0
    template <typename E> requires std::is_enum_v<E> && requires { EnumNames<E>::Values; }
    struct TypeDescription<E>
    {
        static constexpr std::string_view kId = "enum";
        static constexpr std::string_view kName = "Choice";

        static bool Read(const nlohmann::ordered_json& j, E& value, const FieldReadContext& context)
        {
            const std::string key = j.get<std::string>();

            for (std::size_t index = 0; index < EnumNames<E>::Values.size(); ++index)
            {
                if (EnumNames<E>::Values[index].Key == key)
                {
                    value = static_cast<E>(index);
                    return true;
                }
            }

            LOG_WARN("[Assets] '{}': unknown {} '{}', using the default", context.File, context.Place, key);
            return false;
        }

        static std::optional<nlohmann::ordered_json> Write(const E& value, ConstAnyPtr)
        {
            const auto index = static_cast<std::size_t>(value);
            return std::string(EnumNames<E>::Values[index < EnumNames<E>::Values.size() ? index : 0].Key);
        }

        static void Describe(TypeBuilder<E>& type)
        {
            type.With(EnumFacet{
                .Names = EnumNames<E>::Values,
                .Get = [](ConstAnyPtr value) { return static_cast<std::size_t>(value.As<E>()); },
                .Set = [](MutAnyPtr value, std::size_t index) { value.As<E>() = static_cast<E>(index); } });
        }
    };

    // Written as a list of its values, always, even without any. Elements that read false are as they were made. Not of
    // bools, as a std::vector<bool> has none to point at.
    template <typename V> requires FieldValue<V> && std::regular<V> && (!std::same_as<V, bool>)
    struct TypeDescription<std::vector<V>>
    {
        static constexpr std::string_view kId = "list";
        static constexpr std::string_view kName = "List";
        using Hints = HintsOf<V>;

        static bool Read(const nlohmann::ordered_json& j, std::vector<V>& values, const FieldReadContext& context)
        {
            if (!j.is_array())
                throw std::runtime_error(std::format("'{}' isn't a list", context.Place));

            values.clear();

            for (const nlohmann::ordered_json& element : j)
            {
                V value{};
                TypeDescription<V>::Read(element, value, context);
                values.push_back(std::move(value));
            }

            return true;
        }

        static std::optional<nlohmann::ordered_json> Write(const std::vector<V>& values, ConstAnyPtr document)
        {
            nlohmann::ordered_json list = nlohmann::ordered_json::array();

            for (const V& value : values)
            {
                std::optional<nlohmann::ordered_json> written = TypeDescription<V>::Write(value, document);
                list.push_back(written ? std::move(*written) : nlohmann::ordered_json());
            }

            return list;
        }

        static void Describe(TypeBuilder<std::vector<V>>& type) { type.With(MakeListFacet<V>()); }
    };

    // Written as an object of its values by name, which is left out when there are none. An element that reads false is
    // dropped, so a missing reference doesn't stay as an empty one.
    template <typename V> requires FieldValue<V> && std::regular<V>
    struct TypeDescription<std::map<std::string, V>>
    {
        static constexpr std::string_view kId = "map";
        static constexpr std::string_view kName = "Map";

        static bool Read(const nlohmann::ordered_json& j, std::map<std::string, V>& values, const FieldReadContext& context)
        {
            values.clear();

            if (!j.is_object())
                return true;

            for (const auto& [name, element] : j.items())
            {
                V value{};
                if (TypeDescription<V>::Read(element, value, FieldReadContext{ context.Document, context.File, name }))
                    values.emplace(name, std::move(value));
            }

            return true;
        }

        static std::optional<nlohmann::ordered_json> Write(const std::map<std::string, V>& values, ConstAnyPtr document)
        {
            if (values.empty())
                return std::nullopt;

            nlohmann::ordered_json object = nlohmann::ordered_json::object();

            for (const auto& [name, value] : values)
            {
                if (std::optional<nlohmann::ordered_json> written = TypeDescription<V>::Write(value, document))
                    object[name] = std::move(*written);
            }

            return object;
        }

        static void Describe(TypeBuilder<std::map<std::string, V>>& type) { type.With(MakeMapFacet<std::map<std::string, V>>()); }
    };
}

#include "crimson/types/type_builder.hpp"
