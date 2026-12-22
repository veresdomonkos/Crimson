#include <algorithm>
#include <array>
#include <string>
#include <vector>

#include <glm/gtc/type_ptr.hpp>

#include <crimson/assets/material.hpp>
#include <crimson/renderer/buffer_layout.hpp>

#include "crimson/editor/panels/asset_field.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/property_fields.hpp"
#include "crimson/editor/ui/widgets.hpp"
#include "plugins.hpp"

namespace crimson::editor
{
    namespace
    {
        // Whether a texture slot's name says it holds values rather than colors
        bool HoldsData(const std::string& slot)
        {
            constexpr std::array kDataWords = { "Normal", "Metallic", "Roughness", "Occlusion", "Mask", "Height" };
            return std::ranges::any_of(kDataWords, [&](const char* word) { return slot.find(word) != std::string::npos; });
        }

        template <typename T>
        std::vector<const T*> SortedByName(const std::unordered_map<PropertyId, T, PropertyIdHash>& map)
        {
            std::vector<const T*> items;
            items.reserve(map.size());

            for (const auto& [id, item] : map)
                items.push_back(&item);

            std::ranges::sort(items, {}, [](const T* item) { return item->Name; });
            return items;
        }

        // The properties and textures a material has are the ones its shader has, which is what the generic fields can't tell
        class MaterialAddon final : public InspectorAddon
        {
        public:
            void FieldChanged(InspectorDraw& draw, const FieldInfo& field) override
            {
                if (field.Key != "shader")
                    return;

                // To know what it has, for the properties and textures that go with it
                draw.Editor.Session.GetAssets().Load(draw.Target.As<Material>().Shader);

                // Not before its picker closes, so Escape can put the old one back with everything it had
                m_prunePending = true;
            }

            void Sections(SectionList& sections, InspectorDraw& draw) override
            {
                Material& material = draw.Target.As<Material>();
                const AssetManager& assets = draw.Editor.Session.GetAssets();

                if (m_prunePending && !draw.Editor.Picker.IsOpen())
                    Prune(draw);

                const Shader* shader = assets.Find(material.Shader);

                if (!shader)
                {
                    sections.Add("", false, [] { ui::Text("The shader can't be used, see the console", ui::TextStyle::Muted); });
                    return;
                }

                const ShaderInterface& shaderInterface = shader->Interface;

                if (!shaderInterface.Properties.empty())
                    sections.Add("Properties", true, [&] { DrawProperties(shaderInterface, material, draw); });

                if (!shaderInterface.Textures.empty())
                    sections.Add("Textures", true, [&] { DrawTextures(shaderInterface, material, draw); });
            }

            void Leave(InspectorDraw& draw) override
            {
                if (m_prunePending)
                    Prune(draw);
            }
        private:
            void Prune(InspectorDraw& draw)
            {
                m_prunePending = false;

                Material* material = draw.Target.TryAs<Material>();
                const Shader* shader = material ? draw.Editor.Session.GetAssets().Find(material->Shader) : nullptr;

                if (shader && materials::PruneToShader(*material, shader->Interface))
                    draw.Changed = true;
            }

            void DrawProperties(const ShaderInterface& shader, Material& data, InspectorDraw& draw)
            {
                // In the order the shader declares them
                std::vector<const ShaderPropertyInfo*> properties;
                properties.reserve(shader.Properties.size());

                for (const auto& [id, info] : shader.Properties)
                    properties.push_back(&info);

                std::ranges::sort(properties, {}, [](const ShaderPropertyInfo* item) { return item->Offset; });

                if (!ui::props::BeginTable("##MaterialProperties"))
                    return;

                for (const ShaderPropertyInfo* info : properties)
                {
                    const ShaderPropertyInfo& property = *info;
                    const std::string& name = property.Name;
                    const bool isFloat = materials::IsFloat(property);

                    // A matrix, which a material can't set
                    if (!isFloat && !materials::IsVector(property))
                        continue;

                    const std::size_t count = shader_data::ComponentCount(property.Type);

                    // What the shader starts the property at, which a reset goes back to
                    std::array<float, 4> defaults{};
                    std::copy_n(property.Default.begin(), std::min(count, property.Default.size()), defaults.begin());

                    // Only as many numbers as the property has, so the unused ones stay 0
                    std::array<float, 4> values = defaults;
                    const auto number = data.Floats.find(name);
                    const auto vector = data.Vectors.find(name);

                    // One that is only in the wrong map is shown as it is drawn, which is by the numbers it has
                    if (vector != data.Vectors.end() && (!isFloat || number == data.Floats.end()))
                        std::copy_n(&vector->second.x, count, values.begin());
                    else if (number != data.Floats.end())
                        values[0] = number->second;

                    const bool isColor = name.find("Color") != std::string::npos;
                    const int channels = static_cast<int>(count);
                    bool edited = false;

                    if (isFloat)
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

                    // From both, as one in the wrong map would be used once the right one has none
                    data.Floats.erase(name);
                    data.Vectors.erase(name);

                    // A value back at the shader's default isn't the material's own anymore, so the file doesn't keep it
                    if (values != defaults)
                    {
                        if (isFloat)
                            data.Floats[name] = values[0];
                        else
                            data.Vectors[name] = glm::make_vec4(values.data());
                    }

                    draw.Changed = true;
                }

                ui::props::EndTable();
            }

            void DrawTextures(const ShaderInterface& shader, Material& data, InspectorDraw& draw)
            {
                if (!ui::props::BeginTable("##MaterialTextures"))
                    return;

                const AssetManager& assets = draw.Editor.Session.GetAssets();

                for (const ShaderMaterialTexture* texture : SortedByName(shader.Textures))
                {
                    const std::string& name = texture->Name;
                    ui::props::BeginRow(name.c_str());

                    const auto used = data.Textures.find(name);
                    const TextureID current = used != data.Textures.end() ? used->second : TextureID{};
                    const Texture* currentTexture = assets.Find(current);
                    TextureID picked = current;

                    ui::NextItemFills();
                    AssetField<Texture>("##Texture", draw.Editor, picked);

                    ui::props::ResetTarget();

                    if (currentTexture && HoldsData(name) && currentTexture->Srgb)
                        ui::Text("This holds data, turn sRGB off on the texture", ui::theme::Warning);

                    // Reset leaves the slot empty, for the shader's own default texture
                    if (ui::props::EndRow(static_cast<bool>(current)))
                        picked = {};

                    if (picked == current)
                        continue;

                    if (picked)
                    {
                        data.Textures[name] = picked;
                        draw.Editor.Session.GetAssets().Load(picked);
                    }
                    else
                    {
                        data.Textures.erase(name);
                    }

                    draw.Changed = true;
                }

                ui::props::EndTable();
            }

            bool m_prunePending = false;
        };

        class MaterialPlugin final : public TypePlugin
        {
        public:
            bool Handles(const TypeInfo& type) const override { return &type == &TypeOf<Material>(); }
            bool DrawsField(const FieldInfo& field) const override { return field.Key == "floats" || field.Key == "vectors" || field.Key == "textures"; }
            std::unique_ptr<InspectorAddon> MakeAddon() const override { return std::make_unique<MaterialAddon>(); }
        };
    }

    std::unique_ptr<TypePlugin> MakeMaterialPlugin()
    {
        return std::make_unique<MaterialPlugin>();
    }
}
