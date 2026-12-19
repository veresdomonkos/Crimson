#include "crimson/types/field_traits.hpp"

#include <array>
#include <charconv>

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

    std::optional<nlohmann::ordered_json> FieldTraits<bool>::Write(const bool& value, ConstAnyPtr)
    {
        return value;
    }

    bool FieldTraits<int32_t>::Read(const nlohmann::ordered_json& j, int32_t& value, const FieldReadContext&)
    {
        value = j.get<int32_t>();
        return true;
    }

    std::optional<nlohmann::ordered_json> FieldTraits<int32_t>::Write(const int32_t& value, ConstAnyPtr)
    {
        return value;
    }

    bool FieldTraits<float>::Read(const nlohmann::ordered_json& j, float& value, const FieldReadContext&)
    {
        value = j.get<float>();
        return true;
    }

    std::optional<nlohmann::ordered_json> FieldTraits<float>::Write(const float& value, ConstAnyPtr)
    {
        return ShortNumber(value);
    }

    bool FieldTraits<glm::vec3>::Read(const nlohmann::ordered_json& j, glm::vec3& value, const FieldReadContext&)
    {
        value = ReadVec3(j);
        return true;
    }

    std::optional<nlohmann::ordered_json> FieldTraits<glm::vec3>::Write(const glm::vec3& value, ConstAnyPtr)
    {
        return WriteVec3(value);
    }

    bool FieldTraits<std::string>::Read(const nlohmann::ordered_json& j, std::string& value, const FieldReadContext&)
    {
        value = j.get<std::string>();
        return true;
    }

    std::optional<nlohmann::ordered_json> FieldTraits<std::string>::Write(const std::string& value, ConstAnyPtr)
    {
        return value;
    }

    bool FieldTraits<Color>::Read(const nlohmann::ordered_json& j, Color& value, const FieldReadContext&)
    {
        value.Rgb = ReadVec3(j);
        return true;
    }

    std::optional<nlohmann::ordered_json> FieldTraits<Color>::Write(const Color& value, ConstAnyPtr)
    {
        return WriteVec3(value.Rgb);
    }
}
