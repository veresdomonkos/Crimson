#include "crimson/types/value_types.hpp"

#include <array>
#include <charconv>
#include <format>
#include <stdexcept>

namespace crimson
{
    static void WalkValue(ConstAnyPtr value, std::string_view place, const std::function<void(ConstAnyPtr, std::string_view)>& visit)
    {
        if (const ListFacet* list = value.Type()->Facets.Find<ListFacet>())
        {
            for (std::size_t index = 0; index < list->Size(value); ++index)
                WalkValue(list->At(value, index), place, visit);
        }
        else if (const MapFacet* map = value.Type()->Facets.Find<MapFacet>())
        {
            for (const std::string& key : map->Keys(value))
                WalkValue(map->Find(value, key), key, visit);
        }
        else
        {
            visit(value, place);
        }
    }

    void ForEachLeaf(ConstAnyPtr value, const std::function<void(ConstAnyPtr, std::string_view)>& visit)
    {
        if (value)
            WalkValue(value, {}, visit);
    }

    void ForEachLeaf(MutAnyPtr value, const std::function<void(MutAnyPtr, std::string_view)>& visit)
    {
        ForEachLeaf(ConstAnyPtr(value), [&](ConstAnyPtr leaf, std::string_view place) { visit(ErasedAccess::Writable(leaf), place); });
    }

    static void WalkJson(const TypeInfo& type, nlohmann::ordered_json& value, std::string_view place,
                         const std::function<void(const TypeInfo&, nlohmann::ordered_json&, std::string_view)>& visit)
    {
        if (const ListFacet* list = type.Facets.Find<ListFacet>())
        {
            if (!value.is_array())
                return;

            for (nlohmann::ordered_json& element : value)
                WalkJson(*list->Element, element, place, visit);
        }
        else if (const MapFacet* map = type.Facets.Find<MapFacet>())
        {
            if (!value.is_object())
                return;

            for (auto& [name, element] : value.items())
                WalkJson(*map->Element, element, name, visit);
        }
        else
        {
            visit(type, value, place);
        }
    }

    void ForEachJsonLeaf(const TypeInfo& type, nlohmann::ordered_json& value,
                         const std::function<void(const TypeInfo&, nlohmann::ordered_json&, std::string_view)>& visit)
    {
        WalkJson(type, value, {}, visit);
    }

    const TypeInfo& LeafOf(const TypeInfo& type)
    {
        if (const ListFacet* list = type.Facets.Find<ListFacet>())
            return LeafOf(*list->Element);

        if (const MapFacet* map = type.Facets.Find<MapFacet>())
            return LeafOf(*map->Element);

        return type;
    }

    // A float's exact value as a double has many digits, so this goes for the shortest that reads back the same
    double ShortNumber(float value)
    {
        std::array<char, 32> buffer{};
        const auto written = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);

        double shortest = value;
        std::from_chars(buffer.data(), written.ptr, shortest);
        return shortest;
    }

    static nlohmann::ordered_json WriteVec3(const glm::vec3& value)
    {
        return { ShortNumber(value.x), ShortNumber(value.y), ShortNumber(value.z) };
    }

    static glm::vec3 ReadVec3(const nlohmann::ordered_json& j)
    {
        return glm::vec3(j.at(0).get<float>(), j.at(1).get<float>(), j.at(2).get<float>());
    }

    bool TypeDescription<bool>::Read(const nlohmann::ordered_json& j, bool& value, const FieldReadContext&)
    {
        value = j.get<bool>();
        return true;
    }

    std::optional<nlohmann::ordered_json> TypeDescription<bool>::Write(const bool& value, ConstAnyPtr)
    {
        return value;
    }

    bool TypeDescription<int32_t>::Read(const nlohmann::ordered_json& j, int32_t& value, const FieldReadContext&)
    {
        value = j.get<int32_t>();
        return true;
    }

    std::optional<nlohmann::ordered_json> TypeDescription<int32_t>::Write(const int32_t& value, ConstAnyPtr)
    {
        return value;
    }

    bool TypeDescription<float>::Read(const nlohmann::ordered_json& j, float& value, const FieldReadContext&)
    {
        value = j.get<float>();
        return true;
    }

    std::optional<nlohmann::ordered_json> TypeDescription<float>::Write(const float& value, ConstAnyPtr)
    {
        return ShortNumber(value);
    }

    bool TypeDescription<glm::vec3>::Read(const nlohmann::ordered_json& j, glm::vec3& value, const FieldReadContext&)
    {
        value = ReadVec3(j);
        return true;
    }

    std::optional<nlohmann::ordered_json> TypeDescription<glm::vec3>::Write(const glm::vec3& value, ConstAnyPtr)
    {
        return WriteVec3(value);
    }

    bool TypeDescription<glm::vec4>::Read(const nlohmann::ordered_json& j, glm::vec4& value, const FieldReadContext& context)
    {
        if (!j.is_array() || j.size() != 4)
            throw std::runtime_error(std::format("'{}' isn't a list of 4 numbers", context.Place));

        value = glm::vec4(j[0].get<float>(), j[1].get<float>(), j[2].get<float>(), j[3].get<float>());
        return true;
    }

    std::optional<nlohmann::ordered_json> TypeDescription<glm::vec4>::Write(const glm::vec4& value, ConstAnyPtr)
    {
        return nlohmann::ordered_json{ ShortNumber(value.x), ShortNumber(value.y), ShortNumber(value.z), ShortNumber(value.w) };
    }

    bool TypeDescription<std::string>::Read(const nlohmann::ordered_json& j, std::string& value, const FieldReadContext&)
    {
        value = j.get<std::string>();
        return true;
    }

    std::optional<nlohmann::ordered_json> TypeDescription<std::string>::Write(const std::string& value, ConstAnyPtr)
    {
        return value;
    }

    bool TypeDescription<Color>::Read(const nlohmann::ordered_json& j, Color& value, const FieldReadContext&)
    {
        value.Rgb = ReadVec3(j);
        return true;
    }

    std::optional<nlohmann::ordered_json> TypeDescription<Color>::Write(const Color& value, ConstAnyPtr)
    {
        return WriteVec3(value.Rgb);
    }
}
