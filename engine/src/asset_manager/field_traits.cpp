#include "crimson/asset_manager/field_traits.hpp"

#include <array>
#include <charconv>

#include "crimson/asset_manager/asset_manager.hpp"

namespace crimson
{
    // A float's exact value as a double has many digits, so this goes for the shortest that reads back the same
    double ShortNumber(float value)
    {
        std::array<char, 32> buffer{};
        const auto written = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);

        double shortest = value;
        std::from_chars(buffer.data(), written.ptr, shortest);
        return shortest;
    }

    const AssetDatabase& DatabaseOf(const AssetManager& assets)
    {
        return assets.Database();
    }

    DocumentContext ContextOf(const AssetManager& assets)
    {
        return assets.Context();
    }

    static nlohmann::ordered_json WriteVec3(const glm::vec3& value)
    {
        return { ShortNumber(value.x), ShortNumber(value.y), ShortNumber(value.z) };
    }

    static glm::vec3 ReadVec3(const nlohmann::ordered_json& j)
    {
        return glm::vec3(j.at(0).get<float>(), j.at(1).get<float>(), j.at(2).get<float>());
    }

    bool FieldTraits<bool>::Read(const nlohmann::ordered_json& j, bool& value, const FieldReadContext&)
    {
        value = j.get<bool>();
        return true;
    }

    std::optional<nlohmann::ordered_json> FieldTraits<bool>::Write(const bool& value, const DocumentContext&)
    {
        return value;
    }

    bool FieldTraits<int32_t>::Read(const nlohmann::ordered_json& j, int32_t& value, const FieldReadContext&)
    {
        value = j.get<int32_t>();
        return true;
    }

    std::optional<nlohmann::ordered_json> FieldTraits<int32_t>::Write(const int32_t& value, const DocumentContext&)
    {
        return value;
    }

    bool FieldTraits<float>::Read(const nlohmann::ordered_json& j, float& value, const FieldReadContext&)
    {
        value = j.get<float>();
        return true;
    }

    std::optional<nlohmann::ordered_json> FieldTraits<float>::Write(const float& value, const DocumentContext&)
    {
        return ShortNumber(value);
    }

    bool FieldTraits<glm::vec3>::Read(const nlohmann::ordered_json& j, glm::vec3& value, const FieldReadContext&)
    {
        value = ReadVec3(j);
        return true;
    }

    std::optional<nlohmann::ordered_json> FieldTraits<glm::vec3>::Write(const glm::vec3& value, const DocumentContext&)
    {
        return WriteVec3(value);
    }

    bool FieldTraits<std::string>::Read(const nlohmann::ordered_json& j, std::string& value, const FieldReadContext&)
    {
        value = j.get<std::string>();
        return true;
    }

    std::optional<nlohmann::ordered_json> FieldTraits<std::string>::Write(const std::string& value, const DocumentContext&)
    {
        return value;
    }

    bool FieldTraits<Color>::Read(const nlohmann::ordered_json& j, Color& value, const FieldReadContext&)
    {
        value.Rgb = ReadVec3(j);
        return true;
    }

    std::optional<nlohmann::ordered_json> FieldTraits<Color>::Write(const Color& value, const DocumentContext&)
    {
        return WriteVec3(value.Rgb);
    }

    bool FieldTraits<EntityID>::Read(const nlohmann::ordered_json& j, EntityID& value, const FieldReadContext&)
    {
        value = EntityID::FromString(j.get<std::string>());
        return true;
    }

    std::optional<nlohmann::ordered_json> FieldTraits<EntityID>::Write(const EntityID& value, const DocumentContext&)
    {
        if (!value)
            return std::nullopt;

        return value.ToString();
    }
}
