#include "crimson_editor/panels/material_sections.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <vector>

#include "crimson_editor/editor_context.hpp"
#include "crimson_editor/panels/asset_field.hpp"
#include "crimson_editor/panels/shader_sections.hpp"
#include "crimson_editor/ui/editor_theme.hpp"
#include "crimson_editor/ui/layout.hpp"
#include "crimson_editor/ui/property_fields.hpp"
#include "crimson_editor/ui/widgets.hpp"

namespace crimson::editor
{
    // Whether a texture slot's name says it holds values rather than colors
    static bool HoldsData(const std::string& slot)
    {
        constexpr std::array kDataWords = { "Normal", "Metallic", "Roughness", "Occlusion", "Mask", "Height" };
        return std::ranges::any_of(kDataWords, [&](const char* word) { return slot.find(word) != std::string::npos; });
    }

    bool PruneToShader(Material& data, const ShaderInterface& shader)
    {
        const std::size_t before = data.Properties.size() + data.Textures.size();

        std::erase_if(data.Properties, [&](const auto& item) { return !shader.Properties.contains(PropertyId(item.first)); });
        std::erase_if(data.Textures, [&](const auto& item) { return !shader.Textures.contains(PropertyId(item.first)); });

        return data.Properties.size() + data.Textures.size() != before;
    }

    bool PruneToShader(Material& data, const AssetManager& assets)
    {
        const Shader* shader = assets.Find(data.Shader);
        return shader && PruneToShader(data, shader->Interface);
    }

    bool MaterialPropertiesSection::Visible(const AssetDraw<Material>& draw) const
    {
        if (!draw.Asset)
            return false;

        // Without the shader there is nothing to tell what it has, which the section says
        const Shader* shader = draw.Context.Session.GetAssets().Find(draw.Asset->Shader);
        return !shader || !shader->Interface.Properties.empty();
    }

    bool MaterialPropertiesSection::Draw(AssetDraw<Material>& draw)
    {
        Material& data = *draw.Document;

        const Shader* shader = draw.Context.Session.GetAssets().Find(data.Shader);
        if (!shader)
        {
            ui::Text("The shader can't be used, see the console", ui::TextStyle::Muted);
            return false;
        }

        // In the order the shader declares them
        std::vector<const ShaderPropertyInfo*> properties;
        properties.reserve(shader->Interface.Properties.size());

        for (const auto& [id, info] : shader->Interface.Properties)
            properties.push_back(&info);

        std::ranges::sort(properties, {}, [](const ShaderPropertyInfo* item) { return item->Offset; });

        if (!ui::props::BeginTable("##MaterialProperties"))
            return false;

        bool changed = false;

        for (const ShaderPropertyInfo* info : properties)
        {
            const ShaderPropertyInfo& property = *info;
            const std::string& name = property.Name;
            const std::size_t count = property.Size / sizeof(float);
            if (count < 1 || count > 4)
                continue;

            // What the shader starts the property at, which a reset goes back to
            std::array<float, 4> defaults{};
            std::copy_n(property.Default.begin(), std::min(count, property.Default.size()), defaults.begin());

            std::array<float, 4> values = defaults;
            if (const auto it = data.Properties.find(name); it != data.Properties.end())
                std::copy_n(it->second.Numbers.begin(), std::min(count, it->second.Numbers.size()), values.begin());

            const bool isColor = name.find("Color") != std::string::npos;
            const int channels = static_cast<int>(count);
            bool edited = false;

            if (count == 1)
            {
                edited = property.Range
                    ? ui::props::Slider(name.c_str(), values[0], property.Range->first, property.Range->second, &defaults[0])
                    : ui::props::Float(name.c_str(), values[0], 0.01f, 0.0f, 0.0f, &defaults[0]);
            }
            else if (isColor && count >= 3)
            {
                edited = ui::props::Color(name.c_str(), values.data(), channels, defaults.data());
            }
            else
            {
                // A range clamps every component to it
                const auto [min, max] = property.Range.value_or(std::pair{ 0.0f, 0.0f });
                edited = ui::props::Floats(name.c_str(), values.data(), channels, 0.01f, min, max, defaults.data());
            }

            if (!edited)
                continue;

            // A value back at the shader's default isn't the material's own anymore, so the file doesn't keep it
            if (std::equal(values.begin(), values.begin() + channels, defaults.begin()))
                data.Properties.erase(name);
            else
                data.Properties[name] = MaterialPropertyValue{ std::vector<float>(values.begin(), values.begin() + channels) };

            changed = true;
        }

        ui::props::EndTable();
        return changed;
    }

    bool MaterialTexturesSection::Visible(const AssetDraw<Material>& draw) const
    {
        if (!draw.Asset)
            return false;

        const Shader* shader = draw.Context.Session.GetAssets().Find(draw.Asset->Shader);
        return shader && !shader->Interface.Textures.empty();
    }

    bool MaterialTexturesSection::Draw(AssetDraw<Material>& draw)
    {
        Material& data = *draw.Document;

        const AssetManager& assets = draw.Context.Session.GetAssets();
        const Shader* shader = assets.Find(data.Shader);
        if (!shader || !ui::props::BeginTable("##MaterialTextures"))
            return false;

        bool changed = false;

        for (const ShaderMaterialTexture* texture : SortedByName(shader->Interface.Textures))
        {
            const std::string& name = texture->Name;
            ui::props::BeginRow(name.c_str());

            const auto used = data.Textures.find(name);
            const TextureID current = used != data.Textures.end() ? used->second : TextureID{};
            const Texture* currentTexture = assets.Find(current);
            TextureID picked = current;

            ui::NextItemFills();
            AssetField<Texture>("##Texture", draw.Context, picked);

            ui::props::ResetTarget();

            if (currentTexture && HoldsData(name) && currentTexture->Settings.Srgb)
                ui::Text("This holds data, turn sRGB off on the texture", ui::theme::Warning);

            // Reset leaves the slot empty, for the shader's own default texture
            if (ui::props::EndRow(static_cast<bool>(current)))
                picked = {};

            if (picked != current)
            {
                if (picked)
                    data.Textures[name] = picked;
                else
                    data.Textures.erase(name);

                changed = true;
            }
        }

        ui::props::EndTable();
        return changed;
    }
}
