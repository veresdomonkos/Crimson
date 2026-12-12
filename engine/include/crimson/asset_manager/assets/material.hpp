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

#include "crimson/asset_manager/asset_id.hpp"
#include "crimson/asset_manager/asset_traits.hpp"
#include "crimson/asset_manager/assets/shader.hpp"
#include "crimson/asset_manager/field_traits.hpp"
#include "crimson/asset_manager/assets/texture.hpp"
#include "crimson/renderer/material_settings.hpp"

namespace crimson
{
    class AssetDatabase;

    // The value of one of a material's properties: 1 to 4 numbers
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
        static std::optional<nlohmann::ordered_json> Write(const MaterialPropertyValue& value, const DocumentContext&);
        static bool WalkReferences(nlohmann::ordered_json&, const DocumentContext&, const RefVisitor&, std::string_view) { return false; }
        static bool FillIds(nlohmann::ordered_json&) { return false; }
        static void ForEachReference(const MaterialPropertyValue&, const DocumentContext&, const std::function<void(AssetID)>&) {}

        // The Inspector draws a material's properties from its shader, which knows what each one is
        template <typename T>
        static bool Draw(std::string_view, MaterialPropertyValue&, const HintsFor<T, MaterialPropertyValue>&, const T&, const MaterialPropertyValue&, const FieldWidgets&)
        {
            return false;
        }
    };

    // What a .mat file says, which is the material: its own document. The GPU's material made from it is GpuAssets'.
    struct Material
    {
        ShaderID Shader;
        MaterialSettings Settings;
        std::map<std::string, MaterialPropertyValue> Properties;
        std::map<std::string, TextureID> Textures;

        bool operator==(const Material&) const = default;
    };

    using MaterialID = TypedAssetID<Material>;

    template <>
    struct AssetTraits<Material>
    {
        static constexpr std::string_view Name = "Material"; // as files have it
        static constexpr std::array<std::string_view, 1> Extensions = { ".mat" };

        using Document = Material;
        static constexpr DocumentFile Stored = DocumentFile::Asset;

        static void Fields(FieldBuilder<Material>& fields);

        // A material with no shader is an error, but still a material to edit
        static std::optional<Material> Import(Material document, ImportSource& source);

        static const Material& DocumentOf(const Material& material) { return material; }
        static Material& DocumentOf(Material& material) { return material; }
        static std::vector<CompanionFile> Companions(const Material&, const AssetInfo&, AssetManager&) { return {}; }
    };

    namespace materials
    {
        // On the engine's lit shader, with a white color
        [[nodiscard]] Material New(const AssetDatabase& assets);
    }

    // The engine's own materials, which every project has
    namespace engine_materials
    {
        // What an empty material slot draws
        [[nodiscard]] MaterialID Default(const AssetDatabase& assets);

        // What a missing material, or one that fails to import, draws: an unlit magenta one, to be seen
        [[nodiscard]] MaterialID Missing(const AssetDatabase& assets);
    }
}
