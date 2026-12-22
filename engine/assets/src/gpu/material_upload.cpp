#include "crimson/assets/gpu/material_upload.hpp"

#include <span>
#include <string>

#include "crimson/core/log.hpp"
#include "crimson/renderer/buffer_layout.hpp"
#include "crimson/renderer/draw_material.hpp"

namespace crimson
{
    MaterialProperties gpu_materials::Values(const Material& material, AssetID id, std::string_view name, const ShaderInterface& shader,
                                            const AssetDatabase& database, const std::function<TextureHandle(TextureID)>& texture,
                                            MaterialWarnings& warnings)
    {
        MaterialProperties values;

        const auto set = [&](const std::string& propertyName, std::span<const float> numbers, bool isFloat)
        {
            const PropertyId property(propertyName);
            const auto found = shader.Properties.find(property);

            if (found == shader.Properties.end())
            {
                // Pruned when the shader of the material changes
                if (warnings.First(id, property))
                    LOG_WARN("[GpuAssets] '{}': the shader has no property '{}'", name, propertyName);

                return;
            }

            const ShaderPropertyInfo& info = found->second;

            if (shader_data::IsMatrix(info.Type))
            {
                if (warnings.First(id, property))
                    LOG_WARN("[GpuAssets] '{}': '{}' is a matrix, which a material can't set", name, propertyName);

                return;
            }

            if (isFloat != materials::IsFloat(info))
            {
                if (warnings.First(id, property))
                {
                    LOG_WARN("[GpuAssets] '{}': '{}' is a {} in the shader, so its value belongs in the material's {}", name, propertyName,
                             shader_data::Name(info.Type), isFloat ? "vectors" : "floats");
                }

                if (isFloat ? material.Vectors.contains(propertyName) : material.Floats.contains(propertyName))
                    return;
            }

            values.SetBytes(property, info.Type, MaterialValueBytes(info, numbers, info.Default));
        };

        for (const auto& [propertyName, value] : material.Floats)
            set(propertyName, { &value, 1 }, true);

        for (const auto& [propertyName, value] : material.Vectors)
            set(propertyName, { &value.x, 4 }, false);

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

            // An empty id is no texture, like a slot that is left out
            if (assigned != material.Textures.end() && assigned->second)
            {
                handle = texture(assigned->second);

                // A missing one has been warned about when it was read
                if (!handle && !database.IsMissing(assigned->second) && warnings.First(id, slot))
                    LOG_WARN("[GpuAssets] '{}': texture '{}' failed to load", name, info.Name);
            }

            values.SetTexture(slot, handle);
        }

        return values;
    }
}
