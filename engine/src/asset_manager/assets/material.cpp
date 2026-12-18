#include "crimson/asset_manager/assets/material.hpp"

#include "crimson/asset_manager/asset_database.hpp"
#include "crimson/asset_manager/asset_manager.hpp"
#include "crimson/asset_manager/field_builder.hpp"
#include "crimson/core/log.hpp"
#include "crimson/types/type_builder.hpp"

#include "types/native_types.hpp"

namespace crimson
{
    constexpr std::string_view kDefaultShaderPath = "engine/shaders/S_Lit.hlsl";
    constexpr std::string_view kDefaultMaterialPath = "engine/materials/M_Default.mat";
    constexpr std::string_view kMissingMaterialPath = "engine/materials/internal/M_Missing.mat";

    bool FieldTraits<MaterialPropertyValue>::Read(const nlohmann::ordered_json& j, MaterialPropertyValue& value, const FieldReadContext& context)
    {
        const std::string name(context.Place);

        try
        {
            if (j.is_number())
            {
                value.Numbers = { j.get<float>() };
                return true;
            }

            if (j.is_array())
            {
                std::vector<float> numbers = j.get<std::vector<float>>();

                if (!numbers.empty() && numbers.size() <= 4)
                {
                    value.Numbers = std::move(numbers);
                    return true;
                }

                LOG_WARN("[Assets] Property '{}': unsupported array size {}", name, numbers.size());
                return false;
            }

            LOG_WARN("[Assets] Property '{}': unsupported value type", name);
        }
        catch (const nlohmann::json::exception& e)
        {
            LOG_WARN("[Assets] Property '{}': {}", name, e.what());
        }

        return false;
    }

    std::optional<nlohmann::ordered_json> FieldTraits<MaterialPropertyValue>::Write(const MaterialPropertyValue& value, const DocumentContext&)
    {
        if (value.Numbers.size() == 1)
            return ShortNumber(value.Numbers[0]);

        nlohmann::ordered_json list = nlohmann::ordered_json::array();
        for (const float number : value.Numbers)
            list.push_back(ShortNumber(number));

        return list;
    }

    // A material with no shader is an error, but still a material to edit
    static bool CheckMaterial(Material& material, ImportSource& source)
    {
        if (!material.Shader)
            LOG_ERROR("[MaterialImporter] '{}': missing 'shader'", source.Info().Path);

        return true;
    }

    void RegisterMaterialTypes(TypeRegistry& types)
    {
        types.Register<Material>("Material", "Material")
            .Asset({ ".mat" })
            .Icon("palette")
            .Color({ 0.66f, 0.42f, 0.52f })
            // Emptied, a material has no shader to draw with
            .Field("shader", "Shader", &Material::Shader, { .Resettable = false })
            .In(&Material::Settings, [](FieldBuilder<MaterialSettings>& settings)
            {
                settings
                    .Field("renderMode", "Render Mode", &MaterialSettings::RenderMode)
                    .Field("cull", "Cull", &MaterialSettings::Cull);
            })
            .Field("properties", "Properties", &Material::Properties)
            .Field("textures", "Textures", &Material::Textures)
            .Check(CheckMaterial)
            .Creatable([](const AssetManager& assets) -> std::optional<Material> { return materials::New(assets.Database()); });
    }

    namespace materials
    {
        Material New(const AssetDatabase& assets)
        {
            Material material;
            material.Shader = assets.Find<Shader>(kDefaultShaderPath);
            material.Properties["Color"] = glm::vec4(1.0f);
            return material;
        }

        bool PruneToShader(Material& material, const ShaderInterface& shader)
        {
            const std::size_t before = material.Properties.size() + material.Textures.size();

            std::erase_if(material.Properties, [&](const auto& item) { return !shader.Properties.contains(PropertyId(item.first)); });
            std::erase_if(material.Textures, [&](const auto& item) { return !shader.Textures.contains(PropertyId(item.first)); });

            return material.Properties.size() + material.Textures.size() != before;
        }
    }

    namespace engine_materials
    {
        MaterialID Default(const AssetDatabase& assets)
        {
            return assets.Find<Material>(kDefaultMaterialPath);
        }

        MaterialID Missing(const AssetDatabase& assets)
        {
            return assets.Find<Material>(kMissingMaterialPath);
        }
    }
}
