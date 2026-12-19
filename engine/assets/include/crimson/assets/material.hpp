#pragma once
#include <array>
#include <initializer_list>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

#include "crimson/assets/asset_id.hpp"
#include "crimson/assets/shader.hpp"
#include "crimson/types/field_traits.hpp"
#include "crimson/assets/texture.hpp"
#include "crimson/renderer/material_settings.hpp"
#include "crimson/types/any_ptr.hpp"

namespace crimson
{
    class AssetDatabase;

    // The value of one of a material's properties: 1 to 16 numbers, as many as a 4x4 matrix has, which is listed row by row.
    // What the shader's property is decides what they become, and a different count is converted, with a warning.
    struct MaterialPropertyValue
    {
        std::vector<float> Numbers;

        MaterialPropertyValue() = default;

        // Written as plainly as the value is: 0.5f, glm::vec3(1, 0, 0), or { 0.1f, 0.2f, 0.3f, 1.0f }
        MaterialPropertyValue(float value) : Numbers{ value } {}
        MaterialPropertyValue(const glm::vec2& value) : Numbers{ value.x, value.y } {}
        MaterialPropertyValue(const glm::vec3& value) : Numbers{ value.x, value.y, value.z } {}
        MaterialPropertyValue(const glm::vec4& value) : Numbers{ value.x, value.y, value.z, value.w } {}
        MaterialPropertyValue(std::initializer_list<float> values) : Numbers(values) {}
        explicit MaterialPropertyValue(std::vector<float> values) : Numbers(std::move(values)) {}

        bool operator==(const MaterialPropertyValue&) const = default;
    };

    // Written as a number for one, and a list of numbers for more. One of another shape is left out, with a warning, the
    // name of the property being the place.
    template <>
    struct FieldTraits<MaterialPropertyValue>
    {
        using Hints = NoHints;

        static bool Read(const nlohmann::ordered_json& j, MaterialPropertyValue& value, const FieldReadContext& context);
        static std::optional<nlohmann::ordered_json> Write(const MaterialPropertyValue& value, ConstAnyPtr);

        // The Inspector draws a material's properties from its shader, which knows what each one is
        template <typename T>
        static bool Draw(std::string_view, MaterialPropertyValue&, const HintsFor<T, MaterialPropertyValue>&, const T&, const MaterialPropertyValue&, const FieldWidgets&)
        {
            return false;
        }
    };

    // What a .mat file says, which is the material, saved whole. The GPU's material made from it is GpuAssets'.
    struct Material
    {
        ShaderID Shader;
        MaterialSettings Settings;
        std::map<std::string, MaterialPropertyValue> Properties;
        std::map<std::string, TextureID> Textures;

        bool operator==(const Material&) const = default;
    };

    using MaterialID = TypedAssetID<Material>;

    namespace materials
    {
        // On the engine's lit shader, with a white color
        [[nodiscard]] Material New(const AssetDatabase& assets);

        // Drops the properties and textures the shader doesn't have, which a material keeps after its shader changes. Returns
        // whether it dropped any.
        bool PruneToShader(Material& material, const ShaderInterface& shader);
    }

    // The engine's own materials, which every project has
    namespace engine_materials
    {
        // What an empty material slot draws
        [[nodiscard]] MaterialID Default(const AssetDatabase& assets);

        // What a missing material, or one that fails to import, draws: an unlit magenta one, to be seen
        [[nodiscard]] MaterialID Missing(const AssetDatabase& assets);
    }

    template <>
    struct TypeDescription<Material>
    {
        static constexpr std::string_view kId = "Material";
        static constexpr std::string_view kName = "Material";

        static void Describe(TypeBuilder<Material>& type);
    };
}
