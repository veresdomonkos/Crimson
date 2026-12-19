#include "crimson/assets/gpu/material_upload.hpp"

#include "crimson/core/log.hpp"
#include "crimson/renderer/draw_material.hpp"

namespace crimson
{
    std::size_t MaterialWarnings::KeyHash::operator()(const Key& key) const
    {
        return std::hash<AssetID>{}(key.Material) ^ (PropertyIdHash{}(key.Property) * 0x9e3779b97f4a7c15ull);
    }

    bool MaterialWarnings::First(AssetID material, PropertyId property)
    {
        return m_warned.insert(Key{ material, property }).second;
    }

    void MaterialWarnings::Forget(AssetID material)
    {
        std::erase_if(m_warned, [&](const Key& key) { return key.Material == material; });
    }

    MaterialProperties gpu_materials::Values(const Material& material, AssetID id, std::string_view name, const ShaderInterface& shader,
                                            const AssetDatabase& database, const std::function<TextureHandle(TextureID)>& texture,
                                            TextureHandle flatNormal, MaterialWarnings& warnings)
    {
        MaterialProperties values;

        for (const auto& [propertyName, value] : material.Properties)
        {
            const PropertyId property(propertyName);
            const auto found = shader.Properties.find(property);

            if (found == shader.Properties.end())
            {
                // Pruned when the shader of the material changes
                if (warnings.First(id, property))
                    LOG_WARN("[GpuAssets] '{}': the shader has no property '{}'", name, propertyName);

                continue;
            }

            const ShaderPropertyInfo& info = found->second;
            const std::size_t count = shader_data::ComponentCount(info.Type);

            if (value.Numbers.size() != count && warnings.First(id, property))
            {
                LOG_WARN("[GpuAssets] '{}': '{}' has {} numbers but its shader property has {}, so {}", name, propertyName, value.Numbers.size(), count,
                         value.Numbers.size() < count ? "the rest come from the shader's default" : "the extra ones are dropped");
            }

            values.SetBytes(property, info.Type, MaterialValueBytes(info, value.Numbers, info.Default));
        }

        // Only a cutout material cuts, so the shader's AlphaCutoff is 0 for any other, which nothing is under
        if (material.Settings.RenderMode != MaterialRenderMode::Cutout)
        {
            const PropertyId cutoff("AlphaCutoff");
            const auto found = shader.Properties.find(cutoff);

            if (found != shader.Properties.end())
                values.SetBytes(cutoff, found->second.Type, MaterialValueBytes(found->second, {}, {}));
        }

        for (const auto& [slotName, textureId] : material.Textures)
        {
            if (!shader.Textures.contains(PropertyId(slotName)) && warnings.First(id, PropertyId(slotName)))
                LOG_WARN("[GpuAssets] '{}': the shader has no texture '{}'", name, slotName);
        }

        for (const auto& [slot, info] : shader.Textures)
        {
            const auto assigned = material.Textures.find(info.Name);
            TextureHandle handle;

            if (assigned != material.Textures.end())
            {
                handle = texture(assigned->second);

                // A missing one has been warned about when it was read
                if (!handle && !database.IsMissing(assigned->second) && warnings.First(id, slot))
                    LOG_WARN("[GpuAssets] '{}': texture '{}' failed to load", name, info.Name);
            }

            // Pointing straight out of the surface, for a normal map that has none
            if (!handle && info.Default == ShaderTextureDefault::Normal)
                handle = flatNormal;

            values.SetTexture(slot, handle);
        }

        return values;
    }
}
