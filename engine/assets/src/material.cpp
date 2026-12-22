#include "crimson/assets/material.hpp"

#include "crimson/assets/asset_database.hpp"
#include "crimson/assets/asset_manager.hpp"
#include "crimson/core/log.hpp"
#include "crimson/renderer/buffer_layout.hpp"
#include "crimson/types/type_builder.hpp"

#include "crimson/assets/asset_builder.hpp"

namespace crimson
{
    constexpr std::string_view kDefaultShaderPath = "engine/shaders/S_Lit.hlsl";
    constexpr std::string_view kDefaultMaterialPath = "engine/materials/M_Default.mat";
    constexpr std::string_view kMissingMaterialPath = "engine/materials/internal/M_Missing.mat";

    // A material with no shader is an error, but still a material to edit
    static bool CheckMaterial(Material& material, ImportSource& source)
    {
        if (!material.Shader)
            LOG_ERROR("[MaterialImporter] '{}': missing 'shader'", source.Info().Path);

        return true;
    }

    void TypeDescription<Material>::Describe(TypeBuilder<Material>& type)
    {
        type.Facet<AssetBuilder<Material>>(std::vector<std::string>{ ".mat" })
            .Icon("palette")
            .Color({ 0.66f, 0.42f, 0.52f })
            // Emptied, a material has no shader to draw with
            .Field("shader", "Shader", &Material::Shader).NotResettable()
            .Field("renderMode", "Render Mode", [](const Material& material) -> const auto& { return material.Settings.RenderMode; })
            .Field("cull", "Cull", [](const Material& material) -> const auto& { return material.Settings.Cull; })
            // The material's plugin draws these, as its shader says which there are
            .Field("floats", "Floats", &Material::Floats).Hidden()
            .Field("vectors", "Vectors", &Material::Vectors).Hidden()
            .Field("textures", "Textures", &Material::Textures).Hidden()
            .Check(CheckMaterial)
            .Creatable([](const AssetManager& assets) -> std::optional<Material> { return materials::New(assets.Database()); });
    }

    namespace materials
    {
        Material New(const AssetDatabase& assets)
        {
            Material material;
            material.Shader = assets.Find<Shader>(kDefaultShaderPath);
            material.Vectors["Color"] = glm::vec4(1.0f);
            return material;
        }

        bool IsFloat(const ShaderPropertyInfo& property)
        {
            return !shader_data::IsMatrix(property.Type) && shader_data::ComponentCount(property.Type) == 1;
        }

        bool IsVector(const ShaderPropertyInfo& property)
        {
            return !shader_data::IsMatrix(property.Type) && shader_data::ComponentCount(property.Type) > 1;
        }

        bool PruneToShader(Material& material, const ShaderInterface& shader)
        {
            const auto has = [&](const std::string& name, bool (*isKind)(const ShaderPropertyInfo&))
            {
                const auto found = shader.Properties.find(PropertyId(name));
                return found != shader.Properties.end() && isKind(found->second);
            };

            std::size_t dropped = std::erase_if(material.Floats, [&](const auto& item) { return !has(item.first, IsFloat); });
            dropped += std::erase_if(material.Vectors, [&](const auto& item) { return !has(item.first, IsVector); });
            dropped += std::erase_if(material.Textures, [&](const auto& item) { return !shader.Textures.contains(PropertyId(item.first)); });

            return dropped > 0;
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
